#include "extract_core.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <map>
#include <memory>
#include <vector>

#include "common.h"
#include "tar_format.h"

namespace tb {
namespace {

bool IsDirectoryW(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(LongPath(path).c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// 逐级创建目录，已存在视为成功。
bool EnsureDirectory(const std::wstring& dir, std::wstring& error) {
    if (dir.empty()) {
        return true;
    }
    std::wstring current;
    size_t i = 0;
    if (dir.size() >= 2 && dir[1] == L':') {
        current = dir.substr(0, 2);
        i = 2;
    } else if (dir.size() >= 2 && dir[0] == L'\\' && dir[1] == L'\\') {
        size_t p = dir.find(L'\\', 2);
        if (p != std::wstring::npos) {
            p = dir.find(L'\\', p + 1);
        }
        if (p == std::wstring::npos) {
            current = dir;
            i = dir.size();
        } else {
            current = dir.substr(0, p);
            i = p;
        }
    }
    while (i < dir.size()) {
        while (i < dir.size() && (dir[i] == L'\\' || dir[i] == L'/')) {
            ++i;
        }
        if (i >= dir.size()) {
            break;
        }
        size_t start = i;
        while (i < dir.size() && dir[i] != L'\\' && dir[i] != L'/') {
            ++i;
        }
        std::wstring part = dir.substr(start, i - start);
        current = current.empty() ? part : current + L"\\" + part;
        if (!CreateDirectoryW(LongPath(current).c_str(), nullptr)) {
            DWORD code = GetLastError();
            if (code != ERROR_ALREADY_EXISTS) {
                error = LastErrorMessage(code);
                return false;
            }
        }
    }
    return true;
}

std::wstring ParentDir(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return std::wstring();
    }
    if (pos == 2 && path.size() >= 3 && path[1] == L':') {
        return path.substr(0, 3);
    }
    return path.substr(0, pos);
}

// 把归档内路径规范化为相对 Windows 路径。
// 返回 false 表示路径不安全（绝对路径、盘符、.. 等）；root 条目（.）返回 true 且 out 为空。
bool NormalizeArcPath(const std::string& utf8, std::wstring& out, bool& unsafe) {
    out.clear();
    unsafe = false;
    std::wstring name = Utf8ToWide(utf8);
    if (name.empty()) {
        return true;
    }
    std::replace(name.begin(), name.end(), L'/', L'\\');
    while (name.size() >= 2 && name[0] == L'.' && name[1] == L'\\') {
        name.erase(0, 2);
    }
    while (!name.empty() && name.front() == L'\\') {
        name.erase(name.begin());
    }
    if (name.size() >= 2 && name[1] == L':') {
        unsafe = true;
        return false;
    }
    std::vector<std::wstring> parts;
    size_t pos = 0;
    while (pos <= name.size()) {
        size_t next = name.find(L'\\', pos);
        if (next == std::wstring::npos) {
            next = name.size();
        }
        std::wstring part = name.substr(pos, next - pos);
        pos = next + 1;
        if (part.empty() || part == L".") {
            continue;
        }
        if (part == L".." || part.find(L':') != std::wstring::npos) {
            unsafe = true;
            return false;
        }
        parts.push_back(std::move(part));
    }
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += L"\\";
        }
        out += parts[i];
    }
    return true;
}

bool UnixToFileTime(int64_t unixSeconds, FILETIME* out) {
    if (unixSeconds <= 0) {
        return false;
    }
    const uint64_t kEpochDiff = 116444736000000000ull;
    ULARGE_INTEGER value;
    value.QuadPart = static_cast<uint64_t>(unixSeconds) * 10000000ull + kEpochDiff;
    out->dwLowDateTime = value.LowPart;
    out->dwHighDateTime = value.HighPart;
    return true;
}

}  // namespace

std::wstring ArchiveBaseName(const std::wstring& tarPath) {
    std::wstring name = BaseName(tarPath);
    std::wstring lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    const wchar_t* suffixes[] = {L".tar.gz", L".tar.zst", L".tar"};
    for (const wchar_t* suffix : suffixes) {
        size_t len = std::wcslen(suffix);
        if (lower.size() > len && lower.compare(lower.size() - len, len, suffix) == 0) {
            return name.substr(0, name.size() - len);
        }
    }
    return name.empty() ? L"archive" : name;
}

bool DirectoryHasEntries(const std::wstring& dir) {
    if (!IsDirectoryW(dir)) {
        return false;
    }
    WIN32_FIND_DATAW data;
    std::wstring pattern = LongPath(dir) + L"\\*";
    HANDLE handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                     nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool hasEntry = false;
    do {
        std::wstring name = data.cFileName;
        if (name != L"." && name != L"..") {
            hasEntry = true;
            break;
        }
    } while (FindNextFileW(handle, &data));
    FindClose(handle);
    return hasEntry;
}

void VerifyExtracted(const std::wstring& destDir, const Manifest& manifest,
                     std::vector<Issue>& issues) {
    for (const auto& file : manifest.files) {
        std::wstring relative;
        bool unsafe = false;
        NormalizeArcPath(file.arc, relative, unsafe);
        if (unsafe) {
            issues.push_back({"unsafe_path", file.arc, "清单条目路径不安全，无法核对"});
            continue;
        }
        if (relative.empty()) {
            continue;
        }
        std::wstring full = destDir + L"\\" + relative;
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!GetFileAttributesExW(LongPath(full).c_str(), GetFileExInfoStandard, &data) ||
            (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            issues.push_back({"missing_extracted", file.arc, "解包后未找到该文件"});
            continue;
        }
        uint64_t actual =
            (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        if (actual != file.size) {
            issues.push_back({"size_extracted", file.arc,
                              "解包文件大小不符 实际" + std::to_string(actual) + "≠清单" +
                                  std::to_string(file.size)});
        }
    }
}

ExtractOutcome ExtractArchive(const std::wstring& tarPath, const std::wstring& destDir,
                              bool verify, CancelToken& cancel, ProgressFn progress) {
    ExtractOutcome outcome;

    Manifest manifest;
    if (verify) {
        const std::wstring manifestPath = ManifestPathFor(tarPath);
        if (!PathExists(manifestPath)) {
            outcome.verifySkipped = true;
        } else {
            std::wstring error;
            if (!ReadManifest(manifestPath, manifest, error)) {
                outcome.issues.push_back({"manifest", "", "无法读取校验清单: " + WideToUtf8(error)});
            } else {
                outcome.verified = true;
            }
        }
    }

    std::wstring dirError;
    if (!EnsureDirectory(destDir, dirError)) {
        throw BackupError("无法创建目标目录：" + WideToUtf8(dirError));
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
    std::vector<char> buffer(1u << 20);

    try {
        TarReader reader(stream);
        TarMember member;
        while (reader.Next(member)) {
            if (cancel.IsSet()) {
                throw Cancelled();
            }
            std::wstring relative;
            bool unsafe = false;
            NormalizeArcPath(member.name, relative, unsafe);
            if (unsafe) {
                outcome.warnings.push_back({"unsafe_path", member.name, "路径不安全，已跳过"});
                reader.SkipData();
                continue;
            }
            if (relative.empty()) {
                // 归档根目录条目 "."，跳过
                reader.SkipData();
                continue;
            }
            std::wstring destPath = destDir + L"\\" + relative;
            if (member.type == '5') {
                if (!EnsureDirectory(destPath, dirError)) {
                    outcome.warnings.push_back(
                        {"mkdir", member.name, "无法创建目录：" + WideToUtf8(dirError)});
                } else {
                    ++outcome.dirs;
                }
                reader.SkipData();
                continue;
            }
            if (member.type != '0') {
                outcome.warnings.push_back({"unsupported", member.name, "不支持的条目类型，已跳过"});
                reader.SkipData();
                continue;
            }
            std::wstring parent = ParentDir(destPath);
            if (!parent.empty() && !EnsureDirectory(parent, dirError)) {
                outcome.issues.push_back(
                    {"write", member.name, "无法创建父目录：" + WideToUtf8(dirError)});
                reader.SkipData();
                continue;
            }
            HANDLE handle = CreateFileW(LongPath(destPath).c_str(), GENERIC_WRITE, 0, nullptr,
                                        CREATE_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                outcome.issues.push_back(
                    {"write", member.name, "无法创建文件：" + WideToUtf8(LastErrorMessage())});
                reader.SkipData();
                continue;
            }
            bool failed = false;
            std::string failMessage;
            try {
                for (;;) {
                    if (cancel.IsSet()) {
                        throw Cancelled();
                    }
                    size_t got = reader.ReadData(buffer.data(), buffer.size());
                    if (got == 0) {
                        break;
                    }
                    DWORD put = 0;
                    if (!WriteFile(handle, buffer.data(), static_cast<DWORD>(got), &put,
                                   nullptr) ||
                        put != got) {
                        failed = true;
                        failMessage = "写入文件失败：" + WideToUtf8(LastErrorMessage());
                        break;
                    }
                }
            } catch (...) {
                CloseHandle(handle);
                RemoveFileQuiet(destPath);
                throw;
            }
            if (failed) {
                CloseHandle(handle);
                RemoveFileQuiet(destPath);
                outcome.issues.push_back({"write", member.name, failMessage});
                reader.SkipData();
                continue;
            }
            FILETIME mtime;
            if (UnixToFileTime(member.mtime, &mtime)) {
                SetFileTime(handle, nullptr, nullptr, &mtime);
            }
            CloseHandle(handle);

            if (actual.find(member.name) != actual.end()) {
                duplicates.push_back(member.name);
            }
            actual[member.name] = member.size;
            ++outcome.files;
            outcome.bytes += member.size;
        }

        // 排空未读尾部，保证哈希覆盖整档
        while (source.Read(buffer.data(), buffer.size()) > 0) {
            if (cancel.IsSet()) {
                throw Cancelled();
            }
        }
    } catch (...) {
        source.Close();
        throw;
    }

    std::string sha = source.Sha256Hex();
    source.Close();

    if (outcome.verified) {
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
        VerifyExtracted(destDir, manifest, outcome.issues);
        outcome.verifiedEntries = manifest.files.size();
    }
    return outcome;
}

}  // namespace tb
