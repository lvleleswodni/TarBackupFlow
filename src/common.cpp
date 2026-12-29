#include "common.h"

#include <algorithm>
#include <cwctype>
#include <vector>

namespace tb {

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return std::string();
    }
    int need = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                   nullptr, 0, nullptr, nullptr);
    if (need <= 0) {
        return std::string();
    }
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        need, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return std::wstring();
    }
    int need = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                   nullptr, 0);
    if (need <= 0) {
        return std::wstring();
    }
    std::wstring out(static_cast<size_t>(need), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        need);
    return out;
}

std::wstring LongPath(const std::wstring& path) {
    if (path.size() >= 4 && path.compare(0, 4, L"\\\\?\\") == 0) {
        return path;
    }
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    return L"\\\\?\\" + path;
}

std::wstring HumanBytes(uint64_t bytes) {
    static const wchar_t* kUnits[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    if (unit == 0) {
        return std::to_wstring(bytes) + L" B";
    }
    wchar_t buf[64] = {0};
    swprintf(buf, 64, L"%.1f %s", value, kUnits[unit]);
    return std::wstring(buf);
}

std::wstring LastErrorMessage(DWORD code) {
    if (code == 0) {
        code = GetLastError();
    }
    if (code == 0) {
        return L"未知错误";
    }
    LPWSTR buffer = nullptr;
    DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::wstring text;
    if (len > 0 && buffer != nullptr) {
        text.assign(buffer, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' ||
                                 text.back() == L' ' || text.back() == L'.')) {
            text.pop_back();
        }
    }
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    if (text.empty()) {
        text = L"错误码 " + std::to_wstring(code);
    }
    return text;
}

std::wstring BaseName(const std::wstring& path) {
    if (path.empty()) {
        return std::wstring();
    }
    std::wstring trimmed = path;
    while (trimmed.size() > 3 &&
           (trimmed.back() == L'\\' || trimmed.back() == L'/')) {
        trimmed.pop_back();
    }
    size_t pos = trimmed.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return trimmed;
    }
    std::wstring name = trimmed.substr(pos + 1);
    if (name.empty()) {
        // 形如 D:\ 的根路径，返回 D:
        if (trimmed.size() >= 2 && trimmed[1] == L':') {
            name = trimmed.substr(0, 2);
        }
    }
    return name;
}

std::wstring PathKey(const std::wstring& path) {
    std::wstring key = path;
    std::replace(key.begin(), key.end(), L'/', L'\\');
    while (key.size() > 3 && key.back() == L'\\') {
        key.pop_back();
    }
    std::transform(key.begin(), key.end(), key.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return key;
}

}  // namespace tb
