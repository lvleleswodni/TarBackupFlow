#pragma once

// SHA-256（FIPS 180-4）增量实现，打包与校验共用。

#include <cstddef>
#include <cstdint>
#include <string>

namespace tb {

class Sha256 {
public:
    Sha256();

    void Update(const void* data, size_t len);

    // 结束计算并返回 64 位小写十六进制摘要；不可重复调用。
    std::string HexDigest();

private:
    void Transform(const uint8_t* block);

    uint32_t state_[8];
    uint64_t total_ = 0;
    uint8_t buffer_[64] = {0};
    size_t buffered_ = 0;
    bool finished_ = false;
};

}  // namespace tb
