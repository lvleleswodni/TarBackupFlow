#include "compress.h"

#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <vector>

#include "common.h"

namespace tb {
namespace {

constexpr size_t kIoChunk = 1u << 20;

void ThrowSys(const char* what) {
    throw BackupError(std::string(what) + "：" + WideToUtf8(LastErrorMessage()));
}

}  // namespace

Compression CompressionFromName(const std::string& name) {
    if (name == "gzip") {
        return Compression::Gzip;
    }
    if (name == "zstd") {
        return Compression::Zstd;
    }
    return Compression::None;
}

std::string CompressionName(Compression compression) {
    switch (compression) {
        case Compression::Gzip:
            return "gzip";
        case Compression::Zstd:
            return "zstd";
        default:
            return "无";
    }
}

std::wstring CompressionExt(Compression compression) {
    switch (compression) {
        case Compression::Gzip:
            return L".tar.gz";
        case Compression::Zstd:
            return L".tar.zst";
        default:
            return L".tar";
    }
}

// ---------------------------------------------------------------------------
// FileSink
// ---------------------------------------------------------------------------
FileSink::FileSink(const std::wstring& path) {
    HANDLE handle = CreateFileW(LongPath(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        ThrowSys("无法创建归档文件");
    }
    handle_ = handle;
}

FileSink::~FileSink() { Close(); }

void FileSink::Write(const void* data, size_t len) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    while (len > 0) {
        DWORD chunk = static_cast<DWORD>(len > (64u << 20) ? (64u << 20) : len);
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(handle_), bytes, chunk, &written, nullptr)) {
            ThrowSys("写入归档失败");
        }
        bytes += written;
        len -= written;
        written_ += written;
        if (written == 0) {
            throw BackupError("写入归档失败：目标磁盘空间不足或设备不可写");
        }
    }
}

void FileSink::Close() {
    if (handle_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
}

// ---------------------------------------------------------------------------
// HashSink
// ---------------------------------------------------------------------------
void HashSink::Write(const void* data, size_t len) {
    hasher_->Update(data, len);
    if (next_ != nullptr) {
        next_->Write(data, len);
    }
}

void HashSink::Finish() {
    if (next_ != nullptr) {
        next_->Finish();
    }
}

// ---------------------------------------------------------------------------
// GzipSink
// ---------------------------------------------------------------------------
GzipSink::GzipSink(ByteSink* next) : next_(next) {
    auto* stream = new z_stream();
    std::memset(stream, 0, sizeof(z_stream));
    int ret = deflateInit2(stream, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY);
    if (ret != Z_OK) {
        delete stream;
        throw BackupError("初始化 gzip 压缩器失败");
    }
    stream_ = stream;
}

GzipSink::~GzipSink() {
    if (stream_ != nullptr) {
        deflateEnd(static_cast<z_stream*>(stream_));
        delete static_cast<z_stream*>(stream_);
        stream_ = nullptr;
    }
}

void GzipSink::Drain(int flush) {
    auto* stream = static_cast<z_stream*>(stream_);
    std::vector<uint8_t> out(64 * 1024);
    for (;;) {
        stream->next_out = out.data();
        stream->avail_out = static_cast<uInt>(out.size());
        int ret = deflate(stream, flush);
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR) {
            throw BackupError("gzip 压缩失败");
        }
        size_t produced = out.size() - stream->avail_out;
        if (produced > 0) {
            next_->Write(out.data(), produced);
        }
        if (flush == Z_FINISH) {
            if (ret == Z_STREAM_END) {
                return;
            }
            if (produced == 0) {
                return;
            }
            continue;
        }
        if (stream->avail_in == 0 && produced < out.size()) {
            return;
        }
        if (produced == 0) {
            return;
        }
    }
}

void GzipSink::Write(const void* data, size_t len) {
    auto* stream = static_cast<z_stream*>(stream_);
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    while (len > 0) {
        uInt chunk = static_cast<uInt>(len > kIoChunk ? kIoChunk : len);
        stream->next_in = const_cast<Bytef*>(bytes);
        stream->avail_in = chunk;
        Drain(Z_NO_FLUSH);
        bytes += chunk;
        len -= chunk;
    }
}

void GzipSink::Finish() {
    if (finished_) {
        return;
    }
    auto* stream = static_cast<z_stream*>(stream_);
    stream->next_in = nullptr;
    stream->avail_in = 0;
    Drain(Z_FINISH);
    finished_ = true;
}

// ---------------------------------------------------------------------------
// ZstdSink
// ---------------------------------------------------------------------------
ZstdSink::ZstdSink(ByteSink* next, int level) : next_(next) {
    ZSTD_CCtx* context = ZSTD_createCCtx();
    if (context == nullptr) {
        throw BackupError("初始化 zstd 压缩器失败");
    }
    ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, level);
    context_ = context;
}

ZstdSink::~ZstdSink() {
    if (context_ != nullptr) {
        ZSTD_freeCCtx(static_cast<ZSTD_CCtx*>(context_));
        context_ = nullptr;
    }
}

void ZstdSink::Write(const void* data, size_t len) {
    auto* context = static_cast<ZSTD_CCtx*>(context_);
    std::vector<uint8_t> out(64 * 1024);
    ZSTD_inBuffer input{data, len, 0};
    while (input.pos < input.size) {
        ZSTD_outBuffer output{out.data(), out.size(), 0};
        size_t ret = ZSTD_compressStream2(context, &output, &input, ZSTD_e_continue);
        if (ZSTD_isError(ret)) {
            throw BackupError(std::string("zstd 压缩失败：") + ZSTD_getErrorName(ret));
        }
        if (output.pos > 0) {
            next_->Write(out.data(), output.pos);
        }
    }
}

void ZstdSink::Finish() {
    if (finished_) {
        return;
    }
    auto* context = static_cast<ZSTD_CCtx*>(context_);
    std::vector<uint8_t> out(64 * 1024);
    ZSTD_inBuffer input{nullptr, 0, 0};
    for (;;) {
        ZSTD_outBuffer output{out.data(), out.size(), 0};
        size_t ret = ZSTD_compressStream2(context, &output, &input, ZSTD_e_end);
        if (ZSTD_isError(ret)) {
            throw BackupError(std::string("zstd 收尾失败：") + ZSTD_getErrorName(ret));
        }
        if (output.pos > 0) {
            next_->Write(out.data(), output.pos);
        }
        if (ret == 0) {
            break;
        }
    }
    finished_ = true;
}

// ---------------------------------------------------------------------------
// FileSource
// ---------------------------------------------------------------------------
FileSource::FileSource(const std::wstring& path, ProgressFn progress, CancelFn cancel)
    : progress_(std::move(progress)), cancel_(std::move(cancel)) {
    HANDLE handle = CreateFileW(LongPath(path).c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                                nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        ThrowSys("无法打开归档");
    }
    handle_ = handle;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(handle, &size)) {
        size_ = static_cast<uint64_t>(size.QuadPart);
    }
    if (progress_) {
        progress_(0, size_);
    }
}

FileSource::~FileSource() { Close(); }

void FileSource::Close() {
    if (handle_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
}

size_t FileSource::Peek(void* buffer, size_t len) {
    if (pending_.empty()) {
        std::string temp(len, '\0');
        DWORD got = 0;
        if (!ReadFile(static_cast<HANDLE>(handle_), temp.data(), static_cast<DWORD>(len), &got,
                      nullptr)) {
            ThrowSys("读取归档失败");
        }
        if (got == 0) {
            return 0;
        }
        temp.resize(got);
        hasher_.Update(temp.data(), temp.size());
        position_ += temp.size();
        if (progress_) {
            progress_(position_, size_);
        }
        pending_ = std::move(temp);
        pendingOffset_ = 0;
    }
    size_t available = pending_.size() - pendingOffset_;
    size_t take = std::min(available, len);
    std::memcpy(buffer, pending_.data() + pendingOffset_, take);
    return take;
}

size_t FileSource::Read(void* buffer, size_t len) {
    if (cancel_ && cancel_()) {
        throw Cancelled();
    }
    uint8_t* out = static_cast<uint8_t*>(buffer);
    size_t produced = 0;
    if (pendingOffset_ < pending_.size()) {
        size_t take = std::min(pending_.size() - pendingOffset_, len);
        std::memcpy(out, pending_.data() + pendingOffset_, take);
        pendingOffset_ += take;
        produced += take;
        out += take;
        len -= take;
    }
    if (len == 0) {
        return produced;
    }
    DWORD got = 0;
    if (!ReadFile(static_cast<HANDLE>(handle_), out, static_cast<DWORD>(len), &got, nullptr)) {
        ThrowSys("读取归档失败");
    }
    if (got > 0) {
        hasher_.Update(out, got);
        position_ += got;
        if (progress_) {
            progress_(position_, size_);
        }
        produced += got;
    }
    return produced;
}

// ---------------------------------------------------------------------------
// GzipSource
// ---------------------------------------------------------------------------
GzipSource::GzipSource(ByteSource* raw) : raw_(raw) {
    auto* stream = new z_stream();
    std::memset(stream, 0, sizeof(z_stream));
    int ret = inflateInit2(stream, 15 + 16);
    if (ret != Z_OK) {
        delete stream;
        throw BackupError("初始化 gzip 解压器失败");
    }
    stream_ = stream;
}

GzipSource::~GzipSource() {
    if (stream_ != nullptr) {
        inflateEnd(static_cast<z_stream*>(stream_));
        delete static_cast<z_stream*>(stream_);
        stream_ = nullptr;
    }
}

size_t GzipSource::Read(void* buffer, size_t len) {
    if (ended_ || len == 0) {
        return 0;
    }
    auto* stream = static_cast<z_stream*>(stream_);
    stream->next_out = static_cast<Bytef*>(buffer);
    stream->avail_out = static_cast<uInt>(len);
    while (stream->avail_out > 0) {
        if (stream->avail_in == 0 && !eof_) {
            in_.resize(kIoChunk);
            size_t got = raw_->Read(in_.data(), in_.size());
            if (got == 0) {
                eof_ = true;
            }
            stream->next_in = reinterpret_cast<Bytef*>(in_.data());
            stream->avail_in = static_cast<uInt>(got);
        }
        if (stream->avail_in == 0 && eof_) {
            throw BackupError("gzip 数据不完整：归档可能被截断");
        }
        int ret = inflate(stream, Z_NO_FLUSH);
        if (ret == Z_STREAM_END) {
            ended_ = true;
            break;
        }
        if (ret != Z_OK && ret != Z_BUF_ERROR) {
            throw BackupError("gzip 解压失败：归档可能已损坏");
        }
        if (ret == Z_BUF_ERROR && stream->avail_in == 0 && eof_) {
            throw BackupError("gzip 数据不完整：归档可能被截断");
        }
    }
    return len - stream->avail_out;
}

// ---------------------------------------------------------------------------
// ZstdSource
// ---------------------------------------------------------------------------
ZstdSource::ZstdSource(ByteSource* raw) : raw_(raw) {
    ZSTD_DStream* stream = ZSTD_createDStream();
    if (stream == nullptr) {
        throw BackupError("初始化 zstd 解压器失败");
    }
    ZSTD_initDStream(stream);
    stream_ = stream;
    in_.resize(kIoChunk);
}

ZstdSource::~ZstdSource() {
    if (stream_ != nullptr) {
        ZSTD_freeDStream(static_cast<ZSTD_DStream*>(stream_));
        stream_ = nullptr;
    }
}

size_t ZstdSource::Read(void* buffer, size_t len) {
    if (ended_ || len == 0) {
        return 0;
    }
    auto* stream = static_cast<ZSTD_DStream*>(stream_);
    ZSTD_outBuffer output{buffer, len, 0};
    while (output.pos < output.size) {
        if (inPos_ >= inSize_) {
            inPos_ = 0;
            inSize_ = raw_->Read(in_.data(), in_.size());
            if (inSize_ == 0) {
                throw BackupError("zstd 数据不完整：归档可能被截断");
            }
        }
        ZSTD_inBuffer input{in_.data(), inSize_, inPos_};
        size_t ret = ZSTD_decompressStream(stream, &output, &input);
        if (ZSTD_isError(ret)) {
            throw BackupError(std::string("zstd 解压失败：") + ZSTD_getErrorName(ret));
        }
        inPos_ = input.pos;
        if (ret == 0) {
            ended_ = true;
            break;
        }
    }
    return output.pos;
}

// ---------------------------------------------------------------------------
// 压缩格式识别
// ---------------------------------------------------------------------------
Compression DetectCompression(FileSource* source) {
    uint8_t magic[4] = {0, 0, 0, 0};
    size_t got = source->Peek(magic, sizeof(magic));
    if (got >= 2 && magic[0] == 0x1F && magic[1] == 0x8B) {
        return Compression::Gzip;
    }
    if (got >= 4 && magic[0] == 0x28 && magic[1] == 0xB5 && magic[2] == 0x2F && magic[3] == 0xFD) {
        return Compression::Zstd;
    }
    return Compression::None;
}

}  // namespace tb
