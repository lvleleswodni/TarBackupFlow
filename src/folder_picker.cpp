#include "folder_picker.h"

#include <shobjidl.h>

#include <algorithm>
#include <iterator>

namespace tb {
namespace {

bool PrepareDialog(HWND owner, const std::wstring& initialDir, const wchar_t* title,
                   bool pickFolders, bool allowMulti, IFileOpenDialog** out) {
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        return false;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    if (pickFolders) {
        options |= FOS_PICKFOLDERS;
    } else {
        options |= FOS_FILEMUSTEXIST;
    }
    if (allowMulti) {
        options |= FOS_ALLOWMULTISELECT;
    }
    dialog->SetOptions(options);
    dialog->SetTitle(title);
    if (!initialDir.empty()) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(initialDir.c_str(), nullptr, IID_PPV_ARGS(&folder))) &&
            folder != nullptr) {
            dialog->SetFolder(folder);
            folder->Release();
        }
    }
    *out = dialog;
    return true;
}

std::vector<std::wstring> CollectResults(IFileOpenDialog* dialog, bool multi) {
    std::vector<std::wstring> result;
    if (multi) {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items)) && items != nullptr) {
            DWORD count = 0;
            items->GetCount(&count);
            for (DWORD i = 0; i < count; ++i) {
                IShellItem* item = nullptr;
                if (FAILED(items->GetItemAt(i, &item)) || item == nullptr) {
                    continue;
                }
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                    result.emplace_back(path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
            items->Release();
        }
        return result;
    }
    IShellItem* item = nullptr;
    if (SUCCEEDED(dialog->GetResult(&item)) && item != nullptr) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
            result.emplace_back(path);
            CoTaskMemFree(path);
        }
        item->Release();
    }
    return result;
}

}  // namespace

std::vector<std::wstring> PickFolders(HWND owner, const std::wstring& initialDir) {
    std::vector<std::wstring> result;
    IFileOpenDialog* dialog = nullptr;
    if (!PrepareDialog(owner, initialDir,
                       L"选择要备份的文件夹（按住 Ctrl 或 Shift 可多选）", true, true, &dialog)) {
        return result;
    }
    if (SUCCEEDED(dialog->Show(owner))) {
        result = CollectResults(dialog, true);
    }
    dialog->Release();
    return result;
}

std::vector<std::wstring> PickArchiveFiles(HWND owner, const std::wstring& initialDir) {
    std::vector<std::wstring> result;
    IFileOpenDialog* dialog = nullptr;
    if (!PrepareDialog(owner, initialDir,
                       L"选择要解包的归档（按住 Ctrl 或 Shift 可多选）", false, true, &dialog)) {
        return result;
    }
    COMDLG_FILTERSPEC types[] = {
        {L"备份归档 (*.tar;*.tar.gz;*.tgz;*.tar.zst)", L"*.tar;*.tar.gz;*.tgz;*.tar.zst"},
        {L"所有文件 (*.*)", L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(std::size(types)), types);
    if (SUCCEEDED(dialog->Show(owner))) {
        result = CollectResults(dialog, true);
    }
    dialog->Release();
    return result;
}

std::wstring PickSingleFolder(HWND owner, const std::wstring& initialDir,
                              const wchar_t* title) {
    std::wstring result;
    IFileOpenDialog* dialog = nullptr;
    if (!PrepareDialog(owner, initialDir, title, true, false, &dialog)) {
        return result;
    }
    if (SUCCEEDED(dialog->Show(owner))) {
        std::vector<std::wstring> picked = CollectResults(dialog, false);
        if (!picked.empty()) {
            result = picked.front();
        }
    }
    dialog->Release();
    return result;
}

}  // namespace tb
