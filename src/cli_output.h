#pragma once

// 命令行输出：图形子系统的程序在 --selftest / --help 时自行挂接控制台。

#include <windows.h>

#include <string>

namespace tb {

class CliOutput {
public:
    static CliOutput& Instance();

    bool Init();
    void WriteLine(const std::wstring& text);
    void Close();

private:
    CliOutput() = default;
    HANDLE handle_ = nullptr;
    bool ownsHandle_ = false;
    bool consoleDevice_ = false;
};

}  // namespace tb
