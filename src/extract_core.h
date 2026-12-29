#pragma once

// 解包核心逻辑：把本工具生成的 tar 归档解到目标目录，并按 .mf 清单核对。

#include <cstdint>
#include <string>
#include <vector>

#include "backup_core.h"

namespace tb {

struct ExtractOutcome {
    uint64_t files = 0;            // 已解出文件数
    uint64_t bytes = 0;            // 已解出字节数
    uint64_t dirs = 0;             // 已创建目录数
    bool verifySkipped = false;    // 勾选校验但未找到 .mf
    bool verified = false;         // 实际执行了校验
    uint64_t verifiedEntries = 0;  // 参与校验的清单条目数
    std::vector<Issue> issues;     // 错误/不符（计入错误数）
    std::vector<Issue> warnings;   // 警告（不安全路径、不支持的条目类型等，不计入错误数）
};

// 解包单个归档到 destDir（调用方已解析出同名子文件夹路径，本函数负责创建。
ExtractOutcome ExtractArchive(const std::wstring& tarPath, const std::wstring& destDir,
                              bool verify, CancelToken& cancel, ProgressFn progress);

// 从归档路径取出不含扩展名的基名：去掉 .tar / .tar.gz / .tar.zst（大小写不敏感）。
std::wstring ArchiveBaseName(const std::wstring& tarPath);

// 目标子目录已存在且非空时返回 true（用于开始前的覆盖确认）。
bool DirectoryHasEntries(const std::wstring& dir);

// 按清单核对解包目录中的文件是否存在且大小一致，问题追加到 issues。
void VerifyExtracted(const std::wstring& destDir, const Manifest& manifest,
                     std::vector<Issue>& issues);

}  // namespace tb
