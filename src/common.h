#pragma once

// 通用工具：编码转换、长路径、体积格式化、错误信息。

#include <windows.h>

#include <cstdint>
#include <string>

namespace tb {

// UTF-8 与 UTF-16 互转，失败时返回空串或尽力转换。
std::string WideToUtf8(const std::wstring& text);
std::wstring Utf8ToWide(const std::string& text);

// Windows 长路径：为绝对路径加 \\?\ 前缀，已带前缀则原样返回。
std::wstring LongPath(const std::wstring& path);

// 把字节数格式化为易读单位，例如 1.5 GB。
std::wstring HumanBytes(uint64_t bytes);

// 取 Win32 最近一次错误的可读说明。
std::wstring LastErrorMessage(DWORD code = 0);

// 取路径的最后一级名称；根路径（如 D:\）返回 D:。
std::wstring BaseName(const std::wstring& path);

// 规范化路径：统一大小写不敏感比较用的键。
std::wstring PathKey(const std::wstring& path);

}  // namespace tb
