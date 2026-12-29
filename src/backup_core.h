#pragma once

// 备份核心逻辑：目录遍历、流式打包、整档校验、自检（与界面无关）。

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "compress.h"
#include "manifest.h"

namespace tb {

struct CancelToken {
    std::atomic<bool> flag{false};
    void Set() { flag.store(true); }
    bool IsSet() const { return flag.load(); }
    void Reset() { flag.store(false); }
};

struct WalkError {
    std::string arc;
    std::string message;
};

struct PackOutcome {
    uint64_t files = 0;
    uint64_t bytes = 0;
    std::vector<WalkError> errors;
    Manifest manifest;
};

struct Issue {
    std::string kind;
    std::string arc;
    std::string message;
};

struct VerifyOutcome {
    uint64_t entries = 0;
    std::vector<Issue> issues;
};

// 统计普通文件数量（用于打包进度分母），跳过 pathsToSkip 中的归档自身。
uint64_t CountFiles(const std::wstring& folder, const std::wstring& skipPath);

// 流式打包一个文件夹，边读边写，不落中间文件。
PackOutcome PackFolder(const std::wstring& folder, const std::wstring& tarPath,
                       Compression compression, const std::wstring& skipPath, CancelToken& cancel,
                       const std::function<void(uint64_t)>& progress);

// 整档校验：顺序读一遍归档，重算 SHA256 与条目清单比对，不读取源文件。
VerifyOutcome VerifyArchive(const std::wstring& tarPath, CancelToken& cancel, ProgressFn progress,
                            uint64_t fileSize);

std::wstring ManifestPathFor(const std::wstring& tarPath);
std::wstring UniqueTarName(const std::wstring& outDir, const std::wstring& base,
                           Compression compression);
std::vector<Compression> AvailableCompressions();
bool PathExists(const std::wstring& path);
bool RemoveFileQuiet(const std::wstring& path);

// 无界面自检，log 用于输出每步结果。
bool RunSelftest(const std::function<void(const std::wstring&)>& log);

}  // namespace tb
