#pragma once

// tar 流式写入与读取（ustar + PAX 扩展头），只依赖字节流抽象。

#include <cstdint>
#include <string>
#include <vector>

#include "compress.h"

namespace tb {

struct TarMember {
    std::string name;  // UTF-8，目录以 '/' 结尾
    char type = '0';   // '0' 普通文件, '5' 目录, '2' 符号链接
    uint64_t size = 0;
    uint32_t mode = 0644;
    int64_t mtime = 0;
    std::string linkname;
};

class TarWriter {
public:
    explicit TarWriter(ByteSink* sink) : sink_(sink) {}

    void AddDirectory(const std::string& name, uint32_t mode, int64_t mtime);
    void BeginFile(const TarMember& member);
    void WriteData(const void* data, size_t len);
    void EndFile();
    void Finish();

private:
    void WriteBlock(const void* block);
    void WritePaxHeader(const std::vector<std::string>& records);
    void WriteHeader(TarMember member, bool sizeInPax);

    ByteSink* sink_;
    uint64_t remaining_ = 0;
    uint64_t padding_ = 0;
    bool finished_ = false;
};

class TarReader {
public:
    explicit TarReader(ByteSource* source) : source_(source) {}

    // 读取下一个成员；到达归档末尾（全零块）返回 false。解析错误抛出 BackupError。
    bool Next(TarMember& member);

    // 读取当前成员的数据区；返回实际读取的字节数，0 表示数据已读完。
    // 数据读完后自动消费 512 字节对齐填充；归档截断时抛 BackupError。
    size_t ReadData(void* buffer, size_t len);

    // 跳过当前成员的数据区。
    void SkipData();

private:
    bool ReadBlock(uint8_t* block);
    void ReadPayload(uint64_t size, std::string& out);
    void DrainRemaining();

    ByteSource* source_;
    std::string pendingName_;
    std::string pendingLink_;
    bool pendingSize_ = false;
    uint64_t pendingSizeValue_ = 0;
    uint64_t dataRemaining_ = 0;
    uint64_t padRemaining_ = 0;
};

}  // namespace tb
