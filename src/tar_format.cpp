#include "tar_format.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "common.h"

namespace tb {
namespace {

constexpr size_t kBlock = 512;
constexpr size_t kMaxMeta = 1u << 20;  // PAX / GNU 长名头部大小上限

void SetString(char* field, size_t fieldLen, const std::string& text) {
    size_t limit = std::min(fieldLen, text.size());
    // 避免把 UTF-8 多字节字符截断成非法序列
    if (limit < text.size()) {
        while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) {
            --limit;
        }
    }
    std::memcpy(field, text.data(), limit);
}

void SetOctal(char* field, size_t fieldLen, uint64_t value) {
    std::snprintf(field, fieldLen, "%0*llo", static_cast<int>(fieldLen - 1),
                  static_cast<unsigned long long>(value));
    field[fieldLen - 1] = '\0';
}

std::string TrimNul(const std::string& text) {
    size_t end = text.find('\0');
    if (end == std::string::npos) {
        return text;
    }
    return text.substr(0, end);
}

std::string GetString(const char* field, size_t fieldLen) {
    size_t len = 0;
    while (len < fieldLen && field[len] != '\0') {
        ++len;
    }
    return std::string(field, len);
}

uint64_t ParseNumeric(const char* field, size_t fieldLen) {
    if (fieldLen == 0) {
        return 0;
    }
    if ((static_cast<unsigned char>(field[0]) & 0x80) != 0) {
        // GNU base-256 编码
        uint64_t value = static_cast<unsigned char>(field[0]) & 0x7F;
        for (size_t i = 1; i < fieldLen; ++i) {
            value = (value << 8) | static_cast<unsigned char>(field[i]);
        }
        return value;
    }
    uint64_t value = 0;
    size_t i = 0;
    while (i < fieldLen && (field[i] == ' ' || field[i] == '\0')) {
        ++i;
    }
    for (; i < fieldLen; ++i) {
        char c = field[i];
        if (c < '0' || c > '7') {
            break;
        }
        value = value * 8 + static_cast<uint64_t>(c - '0');
    }
    return value;
}

std::string MakePaxRecord(const std::string& key, const std::string& value) {
    std::string body = " " + key + "=" + value + "\n";
    size_t total = body.size();
    for (;;) {
        size_t candidate = body.size() + std::to_string(total).size();
        if (candidate == total) {
            break;
        }
        total = candidate;
    }
    return std::to_string(total) + body;
}

}  // namespace

// ---------------------------------------------------------------------------
// TarWriter
// ---------------------------------------------------------------------------
void TarWriter::WriteBlock(const void* block) { sink_->Write(block, kBlock); }

void TarWriter::WritePaxHeader(const std::vector<std::string>& records) {
    std::string payload;
    for (const auto& record : records) {
        payload += record;
    }
    TarMember header;
    header.name = "PaxHeaders";
    header.type = 'x';
    header.size = payload.size();
    header.mode = 0644;
    header.mtime = 0;
    WriteHeader(header, false);
    if (!payload.empty()) {
        sink_->Write(payload.data(), payload.size());
        size_t padding = (kBlock - payload.size() % kBlock) % kBlock;
        if (padding > 0) {
            std::string zeros(padding, '\0');
            sink_->Write(zeros.data(), zeros.size());
        }
    }
}

void TarWriter::WriteHeader(TarMember member, bool sizeInPax) {
    char block[kBlock];
    std::memset(block, 0, sizeof(block));

    SetString(block + 0, 100, member.name);
    SetOctal(block + 100, 8, member.type == '5' ? 0755 : member.mode);
    SetOctal(block + 108, 8, 0);  // uid
    SetOctal(block + 116, 8, 0);  // gid
    SetOctal(block + 124, 12, sizeInPax ? 0 : member.size);
    SetOctal(block + 136, 12, member.mtime > 0 ? static_cast<uint64_t>(member.mtime) : 0);
    std::memset(block + 148, ' ', 8);  // 校验和字段先填空格
    block[156] = member.type;
    if (!member.linkname.empty()) {
        SetString(block + 157, 100, member.linkname);
    }
    std::memcpy(block + 257, "ustar", 6);
    std::memcpy(block + 263, "00", 2);

    uint64_t checksum = 0;
    for (size_t i = 0; i < kBlock; ++i) {
        checksum += static_cast<unsigned char>(block[i]);
    }
    std::snprintf(block + 148, 8, "%06llo", static_cast<unsigned long long>(checksum));
    block[154] = '\0';
    block[155] = ' ';
    WriteBlock(block);
}

void TarWriter::AddDirectory(const std::string& name, uint32_t mode, int64_t mtime) {
    std::string dirName = name;
    if (dirName.empty()) {
        dirName = ".";
    }
    if (dirName.back() != '/') {
        dirName += '/';
    }
    std::vector<std::string> records;
    if (dirName.size() > 100) {
        records.push_back(MakePaxRecord("path", dirName));
    }
    if (!records.empty()) {
        WritePaxHeader(records);
    }
    TarMember member;
    member.name = dirName;
    member.type = '5';
    member.mode = mode;
    member.mtime = mtime;
    member.size = 0;
    WriteHeader(member, false);
}

void TarWriter::BeginFile(const TarMember& member) {
    std::vector<std::string> records;
    bool sizeInPax = false;
    if (member.name.size() > 100) {
        records.push_back(MakePaxRecord("path", member.name));
    }
    if (member.size > 077777777777ull) {
        records.push_back(MakePaxRecord("size", std::to_string(member.size)));
        sizeInPax = true;
    }
    if (member.mtime < 0) {
        records.push_back(MakePaxRecord("mtime", "0"));
    }
    if (!records.empty()) {
        WritePaxHeader(records);
    }
    TarMember header = member;
    if (header.mtime < 0) {
        header.mtime = 0;
    }
    WriteHeader(header, sizeInPax);
    remaining_ = member.size;
    padding_ = (kBlock - (member.size % kBlock)) % kBlock;
}

void TarWriter::WriteData(const void* data, size_t len) {
    if (len == 0) {
        return;
    }
    if (len > remaining_) {
        throw BackupError("内部错误：写入数据超过声明的文件大小");
    }
    sink_->Write(data, len);
    remaining_ -= len;
}

void TarWriter::EndFile() {
    if (remaining_ != 0) {
        throw BackupError("源文件读取不足，归档中止");
    }
    if (padding_ > 0) {
        static const char kZeros[kBlock] = {0};
        sink_->Write(kZeros, static_cast<size_t>(padding_));
        padding_ = 0;
    }
}

void TarWriter::Finish() {
    if (finished_) {
        return;
    }
    static const char kZeros[kBlock * 2] = {0};
    sink_->Write(kZeros, sizeof(kZeros));
    finished_ = true;
}

// ---------------------------------------------------------------------------
// TarReader
// ---------------------------------------------------------------------------
bool TarReader::ReadBlock(uint8_t* block) {
    size_t got = 0;
    while (got < kBlock) {
        size_t n = source_->Read(block + got, kBlock - got);
        if (n == 0) {
            break;
        }
        got += n;
    }
    if (got == 0) {
        return false;
    }
    if (got < kBlock) {
        throw BackupError("归档不完整：头部块被截断");
    }
    return true;
}

void TarReader::ReadPayload(uint64_t size, std::string& out) {
    if (size > kMaxMeta) {
        throw BackupError("归档格式错误：扩展头过大");
    }
    out.assign(static_cast<size_t>(size), '\0');
    size_t got = 0;
    while (got < size) {
        size_t n = source_->Read(out.data() + got, static_cast<size_t>(size - got));
        if (n == 0) {
            throw BackupError("归档不完整：扩展头被截断");
        }
        got += n;
    }
    size_t padding = (kBlock - (size % kBlock)) % kBlock;
    uint8_t scratch[kBlock];
    size_t skipped = 0;
    while (skipped < padding) {
        size_t n = source_->Read(scratch, padding - skipped);
        if (n == 0) {
            throw BackupError("归档不完整：扩展头填充被截断");
        }
        skipped += n;
    }
}

void TarReader::DrainRemaining() {
    uint8_t scratch[8192];
    uint64_t left = dataRemaining_ + padRemaining_;
    while (left > 0) {
        size_t want = static_cast<size_t>(std::min<uint64_t>(left, sizeof(scratch)));
        size_t n = source_->Read(scratch, want);
        if (n == 0) {
            throw BackupError("归档不完整：文件数据被截断");
        }
        left -= n;
    }
    dataRemaining_ = 0;
    padRemaining_ = 0;
}

size_t TarReader::ReadData(void* buffer, size_t len) {
    if (dataRemaining_ == 0) {
        DrainRemaining();
        return 0;
    }
    if (len == 0) {
        return 0;
    }
    size_t want = static_cast<size_t>(std::min<uint64_t>(len, dataRemaining_));
    size_t got = source_->Read(buffer, want);
    if (got == 0) {
        throw BackupError("归档不完整：文件数据被截断");
    }
    dataRemaining_ -= got;
    if (dataRemaining_ == 0) {
        DrainRemaining();
    }
    return got;
}

void TarReader::SkipData() { DrainRemaining(); }

bool TarReader::Next(TarMember& member) {
    for (;;) {
        uint8_t block[kBlock];
        if (!ReadBlock(block)) {
            return false;
        }
        bool allZero = true;
        for (size_t i = 0; i < kBlock; ++i) {
            if (block[i] != 0) {
                allZero = false;
                break;
            }
        }
        if (allZero) {
            return false;
        }
        // 校验和
        uint64_t expected = ParseNumeric(reinterpret_cast<const char*>(block) + 148, 8);
        uint64_t actual = 0;
        for (size_t i = 0; i < kBlock; ++i) {
            unsigned char byte = block[i];
            if (i >= 148 && i < 156) {
                byte = ' ';
            }
            actual += byte;
        }
        if (expected != 0 && expected != actual) {
            throw BackupError("归档头部校验和错误：归档可能已损坏");
        }

        std::string name = GetString(reinterpret_cast<const char*>(block), 100);
        char type = static_cast<char>(block[156]);
        uint64_t size = ParseNumeric(reinterpret_cast<const char*>(block) + 124, 12);
        std::string magic = GetString(reinterpret_cast<const char*>(block) + 257, 6);
        if (magic.compare(0, 5, "ustar") == 0) {
            std::string prefix = GetString(reinterpret_cast<const char*>(block) + 345, 155);
            if (!prefix.empty()) {
                name = prefix + "/" + name;
            }
        }

        if (type == 'x' || type == 'g' || type == 'L' || type == 'K') {
            std::string payload;
            ReadPayload(size, payload);
            if (type == 'L') {
                pendingName_ = TrimNul(payload);
            } else if (type == 'K') {
                pendingLink_ = TrimNul(payload);
            } else if (type == 'x') {
                size_t pos = 0;
                while (pos < payload.size()) {
                    size_t space = payload.find(' ', pos);
                    if (space == std::string::npos) {
                        break;
                    }
                    size_t recordLen = 0;
                    try {
                        recordLen = std::stoul(payload.substr(pos, space - pos));
                    } catch (const std::exception&) {
                        break;
                    }
                    if (recordLen == 0 || pos + recordLen > payload.size()) {
                        break;
                    }
                    std::string record = payload.substr(space + 1, pos + recordLen - space - 2);
                    size_t eq = record.find('=');
                    if (eq != std::string::npos) {
                        std::string key = record.substr(0, eq);
                        std::string value = record.substr(eq + 1);
                        if (key == "path") {
                            pendingName_ = value;
                        } else if (key == "linkpath") {
                            pendingLink_ = value;
                        } else if (key == "size") {
                            try {
                                pendingSizeValue_ = std::stoull(value);
                                pendingSize_ = true;
                            } catch (const std::exception&) {
                            }
                        }
                    }
                    pos += recordLen;
                }
            }
            continue;
        }

        if (!pendingName_.empty()) {
            name = pendingName_;
            pendingName_.clear();
        }
        if (pendingSize_) {
            size = pendingSizeValue_;
            pendingSize_ = false;
            pendingSizeValue_ = 0;
        }

        member = TarMember();
        member.name = name;
        member.type = (type == '\0') ? '0' : type;
        member.size = size;
        member.linkname = pendingLink_;
        pendingLink_.clear();
        dataRemaining_ = size;
        padRemaining_ = (kBlock - (size % kBlock)) % kBlock;
        return true;
    }
}

}  // namespace tb
