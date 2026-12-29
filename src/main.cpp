#include <windows.h>

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <string>

#include "backup_core.h"
#include "cli_output.h"
#include "ui_main.h"

namespace {

constexpr wchar_t kVersion[] = L"1.0";

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using SetContextFn = BOOL(WINAPI*)(HANDLE);
        auto setContext =
            reinterpret_cast<SetContextFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (setContext != nullptr) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
            if (setContext(reinterpret_cast<HANDLE>(-4))) {
                return;
            }
        }
    }
    SetProcessDPIAware();
}

void PrintHelp() {
    auto& out = tb::CliOutput::Instance();
    out.WriteLine(L"TarBackupFlow " + std::wstring(kVersion));
    out.WriteLine(L"");
    out.WriteLine(L"用法:");
    out.WriteLine(L"  TarBackupFlow.exe              启动图形界面");
    out.WriteLine(L"  TarBackupFlow.exe --selftest   无界面自检（打包 + 校验核心逻辑）");
    out.WriteLine(L"  TarBackupFlow.exe --version    显示版本号");
    out.WriteLine(L"  TarBackupFlow.exe --help       显示本帮助");
    out.WriteLine(L"");
    out.WriteLine(L"图形界面：添加并勾选要备份的文件夹，选择输出目录（建议为另一块盘），");
    out.WriteLine(L"选择压缩方式后点击「开始备份」。每个文件夹生成一个归档与同名 .mf 校验清单。");
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int showCommand) {
    EnableDpiAwareness();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool selftest = false;
    bool help = false;
    bool version = false;
    if (argv != nullptr) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--selftest") {
                selftest = true;
            } else if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
                help = true;
            } else if (arg == L"--version") {
                version = true;
            }
        }
        LocalFree(argv);
    }

    if (help || version || selftest) {
        auto& out = tb::CliOutput::Instance();
        out.Init();
        if (version) {
            out.WriteLine(std::wstring(L"TarBackupFlow ") + kVersion);
            return 0;
        }
        if (help) {
            PrintHelp();
            return 0;
        }
        bool ok = tb::RunSelftest([](const std::wstring& line) {
            tb::CliOutput::Instance().WriteLine(line);
        });
        return ok ? 0 : 1;
    }

    INITCOMMONCONTROLSEX controls = {sizeof(INITCOMMONCONTROLSEX),
                                     ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS |
                                         ICC_STANDARD_CLASSES | ICC_BAR_CLASSES |
                                         ICC_TAB_CLASSES};
    InitCommonControlsEx(&controls);
    LoadLibraryW(L"Msftedit.dll");

    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    tb::MainWindow window;
    int code = window.Run(showCommand);

    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return code;
}
