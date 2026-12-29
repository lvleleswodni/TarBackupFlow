#include "backup_core.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <iterator>
#include <map>
#include <memory>
#include <vector>

#include "common.h"
#include "extract_core.h"
#include "tar_format.h"

namespace tb {
namespace {

std::wstring TempDirPath(const std::wstring& suffix) {
    wchar_t buffer[MAX_PATH * 2] = {0};
    DWORD len = GetTempPathW(static_cast<DWORD>(std::size(buffer)), buffer);
    std::wstring base(buffer, len);
    if (!base.empty() && base.back() != L'\\') {
        base += L'\\';
    }
    return base + suffix;
}

int64_t FileTimeToUnix(const FILETIME& ft) {
    ULARGE_INTEGER value;
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    const uint64_t kEpochDiff = 116444736000000000ull;
    if (value.QuadPart < kEpochDiff) {
        return 0;
    }
    return static_cast<int64_t>((value.QuadPart - kEpochDiff) / 10000000ull);
}

std::string NowString() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02d", st.wYear, st.wMonth,
                  st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buffer;
}

struct DirEntry {
    std::wstring name;
    bool isDir = false;
    uint64_t size = 0;
    int64_t mtime = 0;
};

bool ListDirectory(const std::wstring& dir, std::vector<DirEntry>& out, std::wstring& error) {
    WIN32_FIND_DATAW data;
    std::wstring pattern = LongPath(dir) + L"\\*";
    HANDLE handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                     nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_NO_MORE_FILES) {
            return true;
        }
        error = LastErrorMessage(code);
        return false;
    }
    do {
        std::wstring name = data.cFileName;
        if (name == L"." || name == L"..") {
            continue;
        }
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            continue;  // 符号链接与联接目录：跳过，避免重复与死循环
        }
        DirEntry entry;
        entry.name = name;
        entry.isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entry.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        entry.mtime = FileTimeToUnix(data.ftLastWriteTime);
        out.push_back(std::move(entry));
    } while (FindNextFileW(handle, &data));
    DWORD last = GetLastError();
    FindClose(handle);
    if (last != ERROR_NO_MORE_FILES) {
        error = LastErrorMessage(last);
        return false;
    }
    std::sort(out.begin(), out.end(), [](const DirEntry& a, const DirEntry& b) {
        return a.name < b.name;
    });
    return true;
}

struct WalkItem {
    std::wstring full;
    std::string arc;
    bool isDir = false;
    uint64_t size = 0;
    int64_t mtime = 0;
};

using WalkCallback = std::function<void(const WalkItem&)>;

// 目录树遍历：与 Python 版顺序一致（当前目录的子目录 → 当前目录的文件 → 递归子目录）。
void WalkDir(const std::wstring& dir, const std::string& rel, const CancelToken& cancel,
             const WalkCallback& callback, std::vector<WalkError>* errors) {
    if (cancel.IsSet()) {
        throw Cancelled();
    }
    std::vector<DirEntry> entries;
    std::wstring error;
    if (!ListDirectory(dir, entries, error)) {
        if (errors != nullptr) {
            errors->push_back({rel.empty() ? "." : rel, WideToUtf8(error)});
        }
        return;
    }
    std::vector<DirEntry> dirs;
    std::vector<DirEntry> files;
    for (const auto& entry : entries) {
        if (entry.isDir) {
            dirs.push_back(entry);
        } else {
            files.push_back(entry);
        }
    }
    auto joinArc = [](const std::string& base, const std::wstring& name) {
        std::string leaf = WideToUtf8(name);
        return base.empty() ? leaf : base + "/" + leaf;
    };
    for (const auto& entry : dirs) {
        WalkItem item;
        item.full = dir + L"\\" + entry.name;
        item.arc = joinArc(rel, entry.name);
        item.isDir = true;
        item.mtime = entry.mtime;
        callback(item);
    }
    for (const auto& entry : files) {
        WalkItem item;
        item.full = dir + L"\\" + entry.name;
        item.arc = joinArc(rel, entry.name);
        item.isDir = false;
        item.size = entry.size;
        item.mtime = entry.mtime;
        callback(item);
    }
    for (const auto& entry : dirs) {
        WalkDir(dir + L"\\" + entry.name, joinArc(rel, entry.name), cancel, callback, errors);
    }
}

void WalkTree(const std::wstring& root, const CancelToken& cancel, const WalkCallback& callback,
              std::vector<WalkError>* errors) {
    WalkItem rootItem;
    rootItem.full = root;
    rootItem.arc = ".";
    rootItem.isDir = true;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (GetFileAttributesExW(LongPath(root).c_str(), GetFileExInfoStandard, &data)) {
        rootItem.mtime = FileTimeToUnix(data.ftLastWriteTime);
    }
    callback(rootItem);
    WalkDir(root, std::string(), cancel, callback, errors);
}

void RecursiveDelete(const std::wstring& dir) {
    std::wstring pattern = LongPath(dir) + L"\\*";
    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                     nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (handle != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = data.cFileName;
            if (name == L"." || name == L"..") {
                continue;
            }
            std::wstring full = dir + L"\\" + name;
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
                RecursiveDelete(full);
            } else {
                SetFileAttributesW(LongPath(full).c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(LongPath(full).c_str());
            }
        } while (FindNextFileW(handle, &data));
        FindClose(handle);
    }
    RemoveDirectoryW(LongPath(dir).c_str());
}

}  // namespace

bool PathExists(const std::wstring& path) {
    return GetFileAttributesW(LongPath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool RemoveFileQuiet(const std::wstring& path) {
    if (path.empty()) {
        return true;
    }
    SetFileAttributesW(LongPath(path).c_str(), FILE_ATTRIBUTE_NORMAL);
    return DeleteFileW(LongPath(path).c_str()) != 0;
}

std::wstring ManifestPathFor(const std::wstring& tarPath) { return tarPath + L".mf"; }

uint64_t CountFiles(const std::wstring& folder, const std::wstring& skipPath) {
    CancelToken never;
    std::wstring skipKey = skipPath.empty() ? std::wstring() : PathKey(skipPath);
    uint64_t count = 0;
    try {
        WalkTree(
            folder, never,
            [&](const WalkItem& item) {
                if (item.isDir) {
                    return;
                }
                if (!skipKey.empty() && PathKey(item.full) == skipKey) {
                    return;
                }
                ++count;
            },
            nullptr);
    } catch (const Cancelled&) {
    }
    return count;
}

PackOutcome PackFolder(const std::wstring& folder, const std::wstring& tarPath,
                       Compression compression, const std::wstring& skipPath, CancelToken& cancel,
                       const std::function<void(uint64_t)>& progress) {
    PackOutcome outcome;
    outcome.manifest.compress = CompressionName(compression);
    outcome.manifest.created = NowString();

    FileSink file(tarPath);
    Sha256 hasher;
    HashSink hashSink(&file, &hasher);
    std::unique_ptr<GzipSink> gzip;
    std::unique_ptr<ZstdSink> zstd;
    ByteSink* top = &hashSink;
    if (compression == Compression::Gzip) {
        gzip.reset(new GzipSink(&hashSink));
        top = gzip.get();
    } else if (compression == Compression::Zstd) {
        zstd.reset(new ZstdSink(&hashSink));
        top = zstd.get();
    }
    TarWriter writer(top);

    const std::wstring skipKey = skipPath.empty() ? std::wstring() : PathKey(skipPath);
    std::vector<char> buffer(1u << 20);

    WalkTree(
        folder, cancel,
        [&](const WalkItem& item) {
            if (cancel.IsSet()) {
                throw Cancelled();
            }
            if (!skipKey.empty() && PathKey(item.full) == skipKey) {
                return;
            }
            if (item.isDir) {
                writer.AddDirectory(item.arc, 0755, item.mtime);
                return;
            }
            HANDLE handle = CreateFileW(LongPath(item.full).c_str(), GENERIC_READ,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                outcome.errors.push_back({item.arc, "无法打开：" + WideToUtf8(LastErrorMessage())});
                return;
            }
            uint64_t size = item.size;
            LARGE_INTEGER fileSize{};
            if (GetFileSizeEx(handle, &fileSize)) {
                size = static_cast<uint64_t>(fileSize.QuadPart);
            }
            TarMember member;
            member.name = item.arc;
            member.type = '0';
            member.size = size;
            member.mode = 0644;
            member.mtime = item.mtime;
            writer.BeginFile(member);
            uint64_t remaining = size;
            while (remaining > 0) {
                if (cancel.IsSet()) {
                    CloseHandle(handle);
                    throw Cancelled();
                }
                DWORD want = static_cast<DWORD>(
                    std::min<uint64_t>(remaining, static_cast<uint64_t>(buffer.size())));
                DWORD got = 0;
                if (!ReadFile(handle, buffer.data(), want, &got, nullptr) || got == 0) {
                    std::wstring reason = LastErrorMessage();
                    CloseHandle(handle);
                    throw BackupError("源文件读取失败或被截断：" + item.arc + "（" +
                                      WideToUtf8(reason) + "）");
                }
                writer.WriteData(buffer.data(), got);
                remaining -= got;
            }
            CloseHandle(handle);
            writer.EndFile();
            outcome.files += 1;
            outcome.bytes += size;
            outcome.manifest.files.push_back({item.arc, size});
            if (progress) {
                progress(outcome.files);
            }
        },
        &outcome.errors);

    writer.Finish();
    top->Finish();
    file.Close();

    outcome.manifest.addedCount = outcome.files;
    outcome.manifest.totalBytes = outcome.bytes;
    outcome.manifest.sha256 = hasher.HexDigest();
    return outcome;
}

VerifyOutcome VerifyArchive(const std::wstring& tarPath, CancelToken& cancel, ProgressFn progress,
                            uint64_t fileSize) {
    VerifyOutcome outcome;
    (void)fileSize;

    const std::wstring manifestPath = ManifestPathFor(tarPath);
    if (!PathExists(manifestPath)) {
        outcome.issues.push_back({"no_manifest", "", "未找到校验清单 .mf，无法校验"});
        return outcome;
    }
    Manifest manifest;
    std::wstring error;
    if (!ReadManifest(manifestPath, manifest, error)) {
        outcome.issues.push_back({"manifest", "", "无法读取校验清单: " + WideToUtf8(error)});
        return outcome;
    }

    FileSource source(tarPath, progress, [&cancel]() { return cancel.IsSet(); });
    Compression compression = DetectCompression(&source);
    std::unique_ptr<GzipSource> gzip;
    std::unique_ptr<ZstdSource> zstd;
    ByteSource* stream = &source;
    if (compression == Compression::Gzip) {
        gzip.reset(new GzipSource(&source));
        stream = gzip.get();
    } else if (compression == Compression::Zstd) {
        zstd.reset(new ZstdSource(&source));
        stream = zstd.get();
    }

    std::map<std::string, uint64_t> actual;
    std::vector<std::string> duplicates;
    uint64_t entries = 0;
    try {
        TarReader reader(stream);
        TarMember member;
        while (reader.Next(member)) {
            if (cancel.IsSet()) {
                throw Cancelled();
            }
            if (member.type == '0') {
                if (actual.find(member.name) != actual.end()) {
                    duplicates.push_back(member.name);
                }
                actual[member.name] = member.size;
                ++entries;
            }
            reader.SkipData();
        }
    } catch (const Cancelled&) {
        source.Close();
        throw;
    } catch (const BackupError& e) {
        source.Close();
        outcome.issues.push_back({"open", "", "无法打开归档: " + e.message});
        return outcome;
    }

    // 排空未读尾部，保证哈希覆盖整档
    std::vector<char> buffer(1u << 20);
    while (source.Read(buffer.data(), buffer.size()) > 0) {
        if (cancel.IsSet()) {
            source.Close();
            throw Cancelled();
        }
    }
    std::string sha = source.Sha256Hex();
    source.Close();

    if (!manifest.sha256.empty() && sha != manifest.sha256) {
        outcome.issues.push_back({"sha256", "", "整档 SHA256 不一致（写入错误或位腐烂）"});
    }
    std::map<std::string, uint64_t> expected;
    for (const auto& file : manifest.files) {
        expected[file.arc] = file.size;
    }
    for (const auto& item : expected) {
        auto found = actual.find(item.first);
        if (found == actual.end()) {
            outcome.issues.push_back({"missing_archive", item.first, "源文件未被备份进归档"});
        } else if (found->second != item.second) {
            outcome.issues.push_back(
                {"size", item.first,
                 "大小不符 归档" + std::to_string(found->second) + "≠清单" +
                     std::to_string(item.second)});
        }
    }
    for (const auto& item : actual) {
        if (expected.find(item.first) == expected.end()) {
            outcome.issues.push_back({"extra", item.first, "归档中存在清单未记录的文件"});
        }
    }
    for (const auto& name : duplicates) {
        outcome.issues.push_back({"duplicate", name, "归档中存在重复条目"});
    }
    outcome.entries = entries;
    return outcome;
}

std::wstring UniqueTarName(const std::wstring& outDir, const std::wstring& base,
                           Compression compression) {
    const std::wstring ext = CompressionExt(compression);
    std::wstring name = BaseName(base);
    if (name.empty()) {
        name = L"backup";
    }
    auto occupied = [&](const std::wstring& candidate) {
        std::wstring full = outDir + L"\\" + candidate;
        return PathExists(full) || PathExists(ManifestPathFor(full));
    };
    std::wstring candidate = name + ext;
    if (!occupied(candidate)) {
        return candidate;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[32] = {0};
    std::swprintf(stamp, std::size(stamp), L"%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth,
                  st.wDay, st.wHour, st.wMinute, st.wSecond);
    for (int suffix = 0; suffix < 100000; ++suffix) {
        std::wstring extra = L"_" + std::wstring(stamp);
        if (suffix > 0) {
            extra += L"_" + std::to_wstring(suffix);
        }
        candidate = name + extra + ext;
        if (!occupied(candidate)) {
            return candidate;
        }
    }
    throw BackupError("无法生成不重复的归档文件名");
}

std::vector<Compression> AvailableCompressions() {
    return {Compression::None, Compression::Gzip, Compression::Zstd};
}

// ---------------------------------------------------------------------------
// 自检
// ---------------------------------------------------------------------------
namespace {

void WriteTestFile(const std::wstring& path, const std::string& content) {
    FILE* file = _wfopen(LongPath(path).c_str(), L"wb");
    if (file == nullptr) {
        throw BackupError("自检：无法创建测试文件");
    }
    fwrite(content.data(), 1, content.size(), file);
    fclose(file);
}

}  // namespace

bool RunSelftest(const std::function<void(const std::wstring&)>& log) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t suffix[64] = {0};
    std::swprintf(suffix, std::size(suffix), L"tar_selftest_%lu_%04d%02d%02d_%02d%02d%02d",
                  GetCurrentProcessId(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                  st.wSecond);
    const std::wstring root = TempDirPath(suffix);
    if (!CreateDirectoryW(LongPath(root).c_str(), nullptr)) {
        log(L"自检失败：无法创建临时目录 " + root);
        return false;
    }
    log(L"自检目录: " + root);

    bool ok = true;
    auto fail = [&](const std::wstring& message) {
        ok = false;
        log(L"自检失败：" + message);
    };

    try {
        const std::wstring src = root + L"\\src";
        const std::wstring out = root + L"\\out";
        CreateDirectoryW(LongPath(out).c_str(), nullptr);
        CreateDirectoryW(LongPath(src).c_str(), nullptr);
        CreateDirectoryW(LongPath(src + L"\\a").c_str(), nullptr);
        CreateDirectoryW(LongPath(src + L"\\a\\sub").c_str(), nullptr);
        CreateDirectoryW(LongPath(src + L"\\b").c_str(), nullptr);
        WriteTestFile(src + L"\\a\\f1.txt", "hello");
        std::string binary;
        for (int i = 0; i < 256; ++i) {
            for (int j = 0; j < 4; ++j) {
                binary.push_back(static_cast<char>(i));
            }
        }
        WriteTestFile(src + L"\\a\\sub\\f2.bin", binary);
        std::string world;
        for (int i = 0; i < 100; ++i) {
            world += "world";
        }
        WriteTestFile(src + L"\\b\\g1.txt", world);
        WriteTestFile(src + L"\\b\\empty.txt", "");
        WriteTestFile(src + L"\\b\\中文名.txt", "unicode");

        CancelToken cancel;
        for (Compression compression : AvailableCompressions()) {
            const std::wstring folder =
                compression == Compression::None ? src + L"\\a" : src + L"\\b";
            const std::wstring base = BaseName(folder);
            const std::wstring tarPath = out + L"\\" + base + CompressionExt(compression);
            PackOutcome packed = PackFolder(folder, tarPath, compression, tarPath, cancel, nullptr);
            std::wstring writeError;
            if (!WriteManifest(ManifestPathFor(tarPath), packed.manifest, writeError)) {
                fail(L"写入清单失败：" + writeError);
                continue;
            }
            VerifyOutcome verified = VerifyArchive(tarPath, cancel, nullptr, 0);
            log(CompressionExt(compression) + L": 打包 " + std::to_wstring(packed.files) +
                L" 文件 / 失败 " + std::to_wstring(packed.errors.size()) + L" / 校验条目 " +
                std::to_wstring(verified.entries) + L" / 不符 " +
                std::to_wstring(verified.issues.size()));
            if (!packed.errors.empty()) {
                fail(L"打包出现失败项");
            }
            if (!verified.issues.empty()) {
                fail(L"校验出现不符项：" + Utf8ToWide(verified.issues.front().message));
            }
        }

        // 破坏未压缩 tar 中某文件的数据字节 → 整档 SHA256 不一致
        const std::wstring plainTar = out + L"\\a.tar";
        if (PathExists(plainTar)) {
            std::string archive;
            FILE* file = _wfopen(LongPath(plainTar).c_str(), L"rb");
            if (file != nullptr) {
                char chunk[65536];
                size_t got = 0;
                while ((got = fread(chunk, 1, sizeof(chunk), file)) > 0) {
                    archive.append(chunk, got);
                }
                fclose(file);
            }
            size_t hit = archive.find("hello");
            if (hit != std::string::npos) {
                archive[hit] = static_cast<char>(archive[hit] ^ 0xFF);
                file = _wfopen(LongPath(plainTar).c_str(), L"wb");
                if (file != nullptr) {
                    fwrite(archive.data(), 1, archive.size(), file);
                    fclose(file);
                }
                VerifyOutcome verified = VerifyArchive(plainTar, cancel, nullptr, 0);
                bool detected = false;
                for (const auto& issue : verified.issues) {
                    if (issue.kind == "sha256") {
                        detected = true;
                    }
                }
                if (detected) {
                    log(L"翻转 tar 数据字节后，校验检出整档 SHA256 不一致。");
                } else {
                    fail(L"破坏数据后未检出 SHA256 不一致");
                }
            } else {
                fail(L"自检归档中未找到预期数据");
            }
        }

        // 另外单独打包 b 目录为未压缩归档，用于后续清单篡改测试
        const std::wstring tarB = out + L"\\b.tar";
        {
            PackOutcome packedB =
                PackFolder(src + L"\\b", tarB, Compression::None, tarB, cancel, nullptr);
            std::wstring writeError;
            if (!WriteManifest(ManifestPathFor(tarB), packedB.manifest, writeError)) {
                fail(L"写入 b.tar 清单失败：" + writeError);
            }
        }
        Manifest manifest;
        std::wstring readError;
        if (PathExists(ManifestPathFor(tarB)) &&
            ReadManifest(ManifestPathFor(tarB), manifest, readError)) {
            manifest.files.push_back({"__fake__.txt", 123});
            std::wstring writeError;
            WriteManifest(ManifestPathFor(tarB), manifest, writeError);
            VerifyOutcome verified = VerifyArchive(tarB, cancel, nullptr, 0);
            bool detected = false;
            for (const auto& issue : verified.issues) {
                if (issue.kind == "missing_archive" && issue.arc == "__fake__.txt") {
                    detected = true;
                }
            }
            if (detected) {
                log(L"清单含虚假条目时，校验检出 missing_archive。");
            } else {
                fail(L"清单虚假条目未被检出");
            }

            // 校验读流期间取消应立即生效
            CancelToken cancelling;
            bool progressSeen = false;
            bool cancelled = false;
            try {
                VerifyArchive(tarB, cancelling,
                              [&](uint64_t, uint64_t) {
                                  progressSeen = true;
                                  cancelling.Set();
                              },
                              0);
            } catch (const Cancelled&) {
                cancelled = true;
            }
            if (cancelled && progressSeen) {
                log(L"校验读流期间取消可及时生效。");
            } else {
                fail(L"校验取消未按预期生效");
            }

            // 清单损坏 → 返回可见的问题
            FILE* broken = _wfopen(LongPath(ManifestPathFor(tarB)).c_str(), L"wb");
            if (broken != nullptr) {
                fwrite("{", 1, 1, broken);
                fclose(broken);
            }
            VerifyOutcome brokenResult = VerifyArchive(tarB, cancel, nullptr, 0);
            bool manifestIssue = false;
            for (const auto& issue : brokenResult.issues) {
                if (issue.kind == "manifest") {
                    manifestIssue = true;
                }
            }
            if (manifestIssue) {
                log(L"清单损坏时，校验检出 manifest 问题。");
            } else {
                fail(L"清单损坏未被检出");
            }
        } else {
            fail(L"自检缺少 b.tar 或清单不可读");
        }

        // -------------------------------------------------------------------
        // 解包与解包后校验
        // -------------------------------------------------------------------
        const std::wstring freshTar = root + L"\\fresh_a.tar";
        {
            PackOutcome packedA =
                PackFolder(src + L"\\a", freshTar, Compression::None, freshTar, cancel, nullptr);
            std::wstring writeError;
            if (!WriteManifest(ManifestPathFor(freshTar), packedA.manifest, writeError)) {
                fail(L"写入 fresh_a.tar 清单失败：" + writeError);
            }
        }
        CancelToken extractCancel;
        auto readAllBytes = [](const std::wstring& path) {
            std::string data;
            FILE* file = _wfopen(LongPath(path).c_str(), L"rb");
            if (file != nullptr) {
                char chunk[65536];
                size_t got = 0;
                while ((got = fread(chunk, 1, sizeof(chunk), file)) > 0) {
                    data.append(chunk, got);
                }
                fclose(file);
            }
            return data;
        };
        auto sizeOf = [](const std::wstring& path) -> uint64_t {
            WIN32_FILE_ATTRIBUTE_DATA attr;
            if (!GetFileAttributesExW(LongPath(path).c_str(), GetFileExInfoStandard, &attr)) {
                return UINT64_MAX;
            }
            return (static_cast<uint64_t>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
        };

        {
            ExtractOutcome ex =
                ExtractArchive(freshTar, root + L"\\extract_plain", true, extractCancel, nullptr);
            if (!ex.issues.empty() || !ex.warnings.empty() || !ex.verified || ex.verifySkipped) {
                fail(L"解包 plain 归档校验异常");
            } else if (readAllBytes(root + L"\\extract_plain\\f1.txt") != "hello" ||
                       sizeOf(root + L"\\extract_plain\\sub\\f2.bin") != 1024) {
                fail(L"解包 plain 归档内容不符");
            } else {
                log(L"解包校验 plain: 文件 " + std::to_wstring(ex.files) + L" / 校验条目 " +
                    std::to_wstring(ex.verifiedEntries) + L" / 问题 0。");
            }
        }
        {
            const std::wstring gz = out + L"\\b.tar.gz";
            const std::wstring zst = out + L"\\b.tar.zst";
            ExtractOutcome g =
                ExtractArchive(gz, root + L"\\extract_gz", true, extractCancel, nullptr);
            ExtractOutcome z =
                ExtractArchive(zst, root + L"\\extract_zst", true, extractCancel, nullptr);
            bool filesOk = sizeOf(root + L"\\extract_gz\\g1.txt") == 500 &&
                           sizeOf(root + L"\\extract_gz\\empty.txt") == 0 &&
                           sizeOf(root + L"\\extract_gz\\中文名.txt") == 7 &&
                           sizeOf(root + L"\\extract_zst\\g1.txt") == 500;
            if (!g.issues.empty() || !z.issues.empty() || !g.verified || !z.verified || !filesOk) {
                fail(L"解包 gzip/zstd 归档失败");
            } else {
                log(L"解包校验 gzip/zstd: 文件 " + std::to_wstring(g.files) + L"/" +
                    std::to_wstring(z.files) + L" / 问题 0。");
            }
        }
        {
            const std::wstring noMf = root + L"\\nomf.tar";
            CopyFileW(LongPath(freshTar).c_str(), LongPath(noMf).c_str(), FALSE);
            ExtractOutcome ex =
                ExtractArchive(noMf, root + L"\\extract_nomf", true, extractCancel, nullptr);
            if (ex.verifySkipped && !ex.verified && ex.issues.empty() &&
                sizeOf(root + L"\\extract_nomf\\f1.txt") == 5) {
                log(L"解包未找到清单时跳过校验。");
            } else {
                fail(L"无清单时未按预期跳过校验");
            }
        }
        {
            const std::wstring badTar = root + L"\\badsha.tar";
            CopyFileW(LongPath(freshTar).c_str(), LongPath(badTar).c_str(), FALSE);
            CopyFileW(LongPath(ManifestPathFor(freshTar)).c_str(),
                      LongPath(ManifestPathFor(badTar)).c_str(), FALSE);
            Manifest bad;
            std::wstring badReadError;
            if (ReadManifest(ManifestPathFor(badTar), bad, badReadError)) {
                bad.sha256.assign(64, '0');
                std::wstring badWriteError;
                WriteManifest(ManifestPathFor(badTar), bad, badWriteError);
                ExtractOutcome ex =
                    ExtractArchive(badTar, root + L"\\extract_badsha", true, extractCancel, nullptr);
                bool detected = false;
                for (const auto& issue : ex.issues) {
                    if (issue.kind == "sha256") {
                        detected = true;
                    }
                }
                if (detected) {
                    log(L"解包校验检出整档 SHA256 不一致。");
                } else {
                    fail(L"解包校验未检出 SHA256 不一致");
                }
            } else {
                fail(L"解包自检未能读取清单副本");
            }
        }
        {
            const std::wstring dest = root + L"\\extract_missing";
            ExtractArchive(freshTar, dest, false, extractCancel, nullptr);
            RemoveFileQuiet(dest + L"\\f1.txt");
            Manifest verifyManifest;
            std::wstring verifyReadError;
            if (ReadManifest(ManifestPathFor(freshTar), verifyManifest, verifyReadError)) {
                std::vector<Issue> issues;
                VerifyExtracted(dest, verifyManifest, issues);
                bool detected = false;
                for (const auto& issue : issues) {
                    if (issue.kind == "missing_extracted" && issue.arc == "f1.txt") {
                        detected = true;
                    }
                }
                if (detected) {
                    log(L"缺失的解出文件可被核对检出。");
                } else {
                    fail(L"缺失的解出文件未被核对检出");
                }
            } else {
                fail(L"解包自检缺少 fresh_a.tar 清单");
            }
        }
    } catch (const std::exception& e) {
        fail(Utf8ToWide(e.what()));
    }

    RecursiveDelete(root);
    if (ok) {
        log(L"自检通过。");
    }
    return ok;
}

}  // namespace tb
