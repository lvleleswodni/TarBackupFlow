#pragma once

// 文件夹选择对话框（系统原生，支持多选）。

#include <windows.h>

#include <string>
#include <vector>

namespace tb {

std::vector<std::wstring> PickFolders(HWND owner, const std::wstring& initialDir);
std::vector<std::wstring> PickArchiveFiles(HWND owner, const std::wstring& initialDir);
std::wstring PickSingleFolder(HWND owner, const std::wstring& initialDir,
                              const wchar_t* title = L"选择输出目录");

}  // namespace tb
