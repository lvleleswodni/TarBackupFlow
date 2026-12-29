#pragma once

// 压缩与哈希的数据流封装。
// 写链：TarWriter -> 压缩层 -> 哈希层 -> 文件（哈希覆盖落盘的全部字节）。
// 读链：文件（边读边算哈希并报告进度）-> 解压层 -> TarReader。

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

#include "sha256.h"

namespace tb {

struct BackupError : public std::exception {
    explicit BackupError(std::string text) : message(std::move(text)) {}
    const char* what() const noexcept override { return message.c_str(); }
    std::string message;
};

// 用户取消，与普通错误区分。
struct Cancelled {};

enum class Compression { None, Gzip, Zstd };

Compression CompressionFromName(const std::string& name);
std::string CompressionName(Compression compression);
std::wstring CompressionExt(Compression compression);

class ByteSink {
public:
    virtual ~ByteSink() = default;
    virtual void Write(const void* data, size_t len) = 0;
    virtual void Finish() {}
};

class ByteSource {
public:
    virtual ~ByteSource() = default;
    // 返回实际读到的字节数，0 表示到达末尾。
    virtual size_t Read(void* buffer, size_t len) = 0;
};

using ProgressFn = std::function<void(uint64_t position, uint64_t total)>;
using CancelFn = std::function<bool()>;

class FileSink : public ByteSink {
public:
    explicit FileSink(const std::wstring& path);
    ~FileSink() override;
    void Write(const void* data, size_t len) override;
    uint64_t Written() const { return written_; }
    void Close();

private:
    void* handle_ = nullptr;
    uint64_t written_ = 0;
};

class HashSink : public ByteSink {
public:
    HashSink(ByteSink* next, Sha256* hasher) : next_(next), hasher_(hasher) {}
    void Write(const void* data, size_t len) override;
    void Finish() override;

private:
    ByteSink* next_;
    Sha256* hasher_;
};

class GzipSink : public ByteSink {
public:
    explicit GzipSink(ByteSink* next);
    ~GzipSink() override;
    void Write(const void* data, size_t len) override;
    void Finish() override;

private:
    void Drain(int flush);

    ByteSink* next_;
    void* stream_ = nullptr;
    bool finished_ = false;
};

class ZstdSink : public ByteSink {
public:
    explicit ZstdSink(ByteSink* next, int level = 3);
    ~ZstdSink() override;
    void Write(const void* data, size_t len) override;
    void Finish() override;

private:
    ByteSink* next_;
    void* context_ = nullptr;
    bool finished_ = false;
};

class FileSource : public ByteSource {
public:
    FileSource(const std::wstring& path, ProgressFn progress, CancelFn cancel);
    ~FileSource() override;
    size_t Read(void* buffer, size_t len) override;
    // 读取但不消费，用于识别压缩格式。
    size_t Peek(void* buffer, size_t len);
    uint64_t Position() const { return position_; }
    uint64_t Size() const { return size_; }
    std::string Sha256Hex() { return hasher_.HexDigest(); }
    void Close();

private:
    void* handle_ = nullptr;
    uint64_t position_ = 0;
    uint64_t size_ = 0;
    Sha256 hasher_;
    ProgressFn progress_;
    CancelFn cancel_;
    std::string pending_;
    size_t pendingOffset_ = 0;
};

class GzipSource : public ByteSource {
public:
    explicit GzipSource(ByteSource* raw);
    ~GzipSource() override;
    size_t Read(void* buffer, size_t len) override;

private:
    ByteSource* raw_;
    void* stream_ = nullptr;
    bool ended_ = false;
    std::string in_;
    bool eof_ = false;
};

class ZstdSource : public ByteSource {
public:
    explicit ZstdSource(ByteSource* raw);
    ~ZstdSource() override;
    size_t Read(void* buffer, size_t len) override;

private:
    ByteSource* raw_;
    void* stream_ = nullptr;
    bool ended_ = false;
    std::string in_;
    size_t inSize_ = 0;
    size_t inPos_ = 0;
};

// 按魔数识别压缩方式（读取文件前若干字节）。
Compression DetectCompression(FileSource* source);

}  // namespace tb
