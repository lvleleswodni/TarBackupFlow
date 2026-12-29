#pragma once

// .mf 校验清单：与 Python 版同 schema 的 JSON 读写。

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tb {

struct ManifestFile {
    std::string arc;
    uint64_t size;
};

struct Manifest {
    int format = 1;
    std::string compress;
    uint64_t addedCount = 0;
    uint64_t totalBytes = 0;
    std::vector<ManifestFile> files;
    std::string sha256;
    std::string created;
};

bool WriteManifest(const std::wstring& path, const Manifest& manifest, std::wstring& error);
bool ReadManifest(const std::wstring& path, Manifest& manifest, std::wstring& error);

}  // namespace tb
