#include "cli_output.h"

#include <cstdio>

#include "common.h"

namespace tb {

CliOutput& CliOutput::Instance() {
    static CliOutput instance;
    return instance;
}

bool CliOutput::Init() {
    if (handle_ != nullptr) {
        return true;
    }
    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (stdoutHandle != nullptr && stdoutHandle != INVALID_HANDLE_VALUE &&
        GetFileType(stdoutHandle) != FILE_TYPE_UNKNOWN) {
        handle_ = stdoutHandle;
        consoleDevice_ = GetFileType(stdoutHandle) == FILE_TYPE_CHAR;
        ownsHandle_ = false;
        return true;
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        HANDLE attached = GetStdHandle(STD_OUTPUT_HANDLE);
        if (attached != nullptr && attached != INVALID_HANDLE_VALUE) {
            handle_ = attached;
            consoleDevice_ = true;
            ownsHandle_ = false;
            return true;
        }
    }
    if (AllocConsole()) {
        HANDLE allocated = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr,
                                       OPEN_EXISTING, 0, nullptr);
        if (allocated != INVALID_HANDLE_VALUE) {
            handle_ = allocated;
            consoleDevice_ = true;
            ownsHandle_ = true;
            return true;
        }
    }
    return false;
}

void CliOutput::WriteLine(const std::wstring& text) {
    if (handle_ == nullptr && !Init()) {
        return;
    }
    if (consoleDevice_) {
        DWORD written = 0;
        WriteConsoleW(handle_, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
        WriteConsoleW(handle_, L"\r\n", 2, &written, nullptr);
        return;
    }
    std::string utf8 = WideToUtf8(text) + "\r\n";
    DWORD written = 0;
    WriteFile(handle_, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
}

void CliOutput::Close() {
    if (ownsHandle_ && handle_ != nullptr) {
        CloseHandle(handle_);
    }
    handle_ = nullptr;
    ownsHandle_ = false;
    consoleDevice_ = false;
}

}  // namespace tb
