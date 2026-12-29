#include "ui_main.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <string>

#include "common.h"
#include "extract_core.h"
#include "folder_picker.h"
#include "manifest.h"

namespace tb {
namespace {

constexpr wchar_t kWindowClass[] = L"TarBackupGuiWindow";
constexpr wchar_t kPageClass[] = L"TarBackupPageWindow";
constexpr wchar_t kGroupClass[] = L"TarBackupGroupWindow";
constexpr wchar_t kTitle[] = L"TarBackupFlow";

constexpr int kIdGroup = 1000;
constexpr int kIdBtnAdd = 1001;
constexpr int kIdBtnRemove = 1002;
constexpr int kIdBtnAll = 1003;
constexpr int kIdBtnNone = 1004;
constexpr int kIdList = 1005;
constexpr int kIdLblOutput = 1006;
constexpr int kIdEditOutput = 1007;
constexpr int kIdBtnBrowse = 1008;
constexpr int kIdLblCompress = 1009;
constexpr int kIdCombo = 1010;
constexpr int kIdChkVerify = 1011;
constexpr int kIdBtnStart = 1012;
constexpr int kIdBtnCancel = 1013;
constexpr int kIdProgress = 1014;
constexpr int kIdStatus = 1015;
constexpr int kIdLog = 1016;
constexpr int kIdTab = 1090;
constexpr int kIdPageBackup = 1080;
constexpr int kIdPageExtract = 1081;
constexpr int kIdExBtnAdd = 1100;
constexpr int kIdExBtnRemove = 1101;
constexpr int kIdExBtnAll = 1102;
constexpr int kIdExBtnNone = 1103;
constexpr int kIdExList = 1104;
constexpr int kIdExLblOutput = 1105;
constexpr int kIdExEditOutput = 1106;
constexpr int kIdExBtnBrowse = 1107;
constexpr int kIdExChkVerify = 1108;
constexpr int kIdExBtnStart = 1109;
constexpr int kIdExBtnCancel = 1110;
constexpr int kIdExGroup = 1111;

// 页面容器窗口过程：把子控件的命令/通知转发给主窗口，并保持白色背景。
LRESULT CALLBACK PageProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_COMMAND || message == WM_NOTIFY) {
        return SendMessageW(GetParent(hwnd), message, wParam, lParam);
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORBTN) {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkColor(dc, RGB(255, 255, 255));
        return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

int ScaleDpi(int value, int dpi);
int GetDpiForHwndCompat(HWND hwnd);

// 自绘分组框：原生 BS_GROUPBOX 绘制时透明且不擦除自身背景，窗口缩放时
// 内部叠放的列表旧边框会永久残留在分组框区域。自绘窗口每次重绘先填白再画边框文字。
LRESULT CALLBACK GroupProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_COMMAND || message == WM_NOTIFY) {
        return SendMessageW(GetParent(hwnd), message, wParam, lParam);
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORBTN) {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkColor(dc, RGB(255, 255, 255));
        return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
    }
    switch (message) {
        case WM_SETFONT:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, static_cast<LONG_PTR>(wParam));
            if (LOWORD(lParam) != 0) {
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        case WM_GETFONT:
            return static_cast<LRESULT>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        case WM_ERASEBKGND:
            return 1;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client;
            GetClientRect(hwnd, &client);
            HBRUSH white = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
            FillRect(dc, &client, white);
            HFONT font = reinterpret_cast<HFONT>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            HFONT oldFont = nullptr;
            if (font != nullptr) {
                oldFont = static_cast<HFONT>(SelectObject(dc, font));
            }
            wchar_t title[256] = {0};
            GetWindowTextW(hwnd, title, static_cast<int>(std::size(title)));
            TEXTMETRICW tm = {0};
            GetTextMetricsW(dc, &tm);
            const int dpi = GetDpiForHwndCompat(hwnd);
            const int frameTop = tm.tmHeight / 2;
            RECT frame = {0, frameTop, client.right - 1, client.bottom - 1};
            HBRUSH line = CreateSolidBrush(RGB(216, 216, 216));
            FrameRect(dc, &frame, line);
            DeleteObject(line);
            if (title[0] != L'\0') {
                const int pad = ScaleDpi(10, dpi);
                RECT textRc = {pad, 0, client.right - pad, tm.tmHeight + ScaleDpi(2, dpi)};
                SIZE size = {0};
                GetTextExtentPoint32W(dc, title, static_cast<int>(wcslen(title)), &size);
                RECT gap = {pad - ScaleDpi(2, dpi), frameTop,
                            pad + size.cx + ScaleDpi(3, dpi), frameTop + 1};
                FillRect(dc, &gap, white);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(50, 50, 50));
                DrawTextW(dc, title, -1, &textRc, DT_LEFT | DT_SINGLELINE | DT_TOP | DT_NOPREFIX);
            }
            if (oldFont != nullptr) {
                SelectObject(dc, oldFont);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

constexpr UINT kMsgLog = WM_APP + 1;
constexpr UINT kMsgStatus = WM_APP + 2;
constexpr UINT kMsgProgress = WM_APP + 3;
constexpr UINT kMsgDone = WM_APP + 4;
constexpr UINT_PTR kTimerClose = 1;

struct LogPayload {
    std::wstring text;
    int tag = 0;
};

struct ProgressPayload {
    uint64_t value = 0;
    uint64_t maximum = 1;
};

struct DonePayload {
    int folders = 0;
    int processed = 0;
    int errors = 0;
    bool cancelled = false;
};

int ScaleDpi(int value, int dpi) { return MulDiv(value, dpi, 96); }

int GetDpiForHwndCompat(HWND hwnd) {
    if (hwnd != nullptr) {
        int dpi = GetDpiForWindow(hwnd);
        if (dpi > 0) {
            return dpi;
        }
    }
    HDC dc = GetDC(hwnd);
    int dpi = dc != nullptr ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc != nullptr) {
        ReleaseDC(hwnd, dc);
    }
    return dpi > 0 ? dpi : 96;
}

uint64_t ProgressUnits(uint64_t value, uint64_t maximum) {
    if (maximum == 0) {
        return value > 0 ? 1000 : 0;
    }
    if (value == 0) {
        return 0;
    }
    return std::min<uint64_t>(1000, value * 1000 / maximum);
}

std::wstring Trim(const std::wstring& text) {
    size_t begin = text.find_first_not_of(L" \t\r\n");
    if (begin == std::wstring::npos) {
        return std::wstring();
    }
    size_t end = text.find_last_not_of(L" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

bool DirectoryExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(LongPath(path).c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

uint64_t FileSizeOf(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(LongPath(path).c_str(), GetFileExInfoStandard, &data)) {
        return 0;
    }
    return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

bool IsInside(const std::wstring& child, const std::wstring& parent) {
    std::wstring a = PathKey(child);
    std::wstring b = PathKey(parent);
    if (a.size() < b.size()) {
        return false;
    }
    if (a.compare(0, b.size(), b) != 0) {
        return false;
    }
    return a.size() == b.size() || a[b.size()] == L'\\';
}

void PostLog(HWND hwnd, const std::wstring& text, int tag) {
    PostMessageW(hwnd, kMsgLog, 0, reinterpret_cast<LPARAM>(new LogPayload{text, tag}));
}

void PostStatus(HWND hwnd, const std::wstring& text) {
    PostMessageW(hwnd, kMsgStatus, 0,
                 reinterpret_cast<LPARAM>(new std::wstring(text)));
}

void PostProgress(HWND hwnd, uint64_t value, uint64_t maximum) {
    PostMessageW(hwnd, kMsgProgress, 0,
                 reinterpret_cast<LPARAM>(new ProgressPayload{value, maximum}));
}

}  // namespace

int MainWindow::Run(int showCommand) {
    instance_ = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {sizeof(WNDCLASSEXW)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kWindowClass;
    wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(101));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    RegisterClassExW(&wc);

    WNDCLASSEXW pageClass = {sizeof(WNDCLASSEXW)};
    pageClass.style = CS_HREDRAW | CS_VREDRAW;
    pageClass.lpfnWndProc = PageProc;
    pageClass.hInstance = instance_;
    pageClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pageClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    pageClass.lpszClassName = kPageClass;
    RegisterClassExW(&pageClass);

    WNDCLASSEXW groupClass = {sizeof(WNDCLASSEXW)};
    groupClass.style = CS_HREDRAW | CS_VREDRAW;
    groupClass.lpfnWndProc = GroupProc;
    groupClass.hInstance = instance_;
    groupClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    groupClass.lpszClassName = kGroupClass;
    RegisterClassExW(&groupClass);

    int initDpi = GetDpiForSystem();
    if (initDpi <= 0) {
        initDpi = 96;
    }
    hwnd_ = CreateWindowExW(0, kWindowClass, kTitle,
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                            ScaleDpi(880, initDpi), ScaleDpi(720, initDpi), nullptr, nullptr,
                            instance_, this);
    if (hwnd_ == nullptr) {
        return 1;
    }
    Layout();
    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd_, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (fontUi_ != nullptr) {
        DeleteObject(fontUi_);
    }
    if (fontBold_ != nullptr) {
        DeleteObject(fontBold_);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return self->HandleMessage(message, wParam, lParam);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE:
            if (!OnCreate()) {
                return -1;
            }
            return 0;
        case WM_SIZE:
            RefreshAll();
            return 0;
        case WM_EXITSIZEMOVE:
            // 拖动或缩放结束后统一重排并同步重绘整棵控件树，消除残影与错位。
            RefreshAll();
            return 0;
        case WM_DPICHANGED: {
            dpi_ = LOWORD(wParam);
            RecreateFonts();
            ApplyFonts();
            auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested != nullptr) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            RefreshAll();
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = ScaleDpi(720, dpi_);
            info->ptMinTrackSize.y = ScaleDpi(560, dpi_);
            return 0;
        }
        case WM_NOTIFY: {
            auto* header = reinterpret_cast<NMHDR*>(lParam);
            if (header != nullptr && header->idFrom == kIdTab && header->code == TCN_SELCHANGE) {
                OnTabChanged();
            }
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == kIdBtnAdd) {
                OnAddFolder();
            } else if (id == kIdBtnRemove) {
                OnRemoveSelected();
            } else if (id == kIdBtnAll) {
                OnSelectAll(true);
            } else if (id == kIdBtnNone) {
                OnSelectAll(false);
            } else if (id == kIdBtnBrowse) {
                OnBrowseOutput();
            } else if (id == kIdBtnStart) {
                OnStart();
            } else if (id == kIdBtnCancel) {
                OnCancel();
            } else if (id == kIdExBtnAdd) {
                OnAddArchive();
            } else if (id == kIdExBtnRemove) {
                OnRemoveSelected();
            } else if (id == kIdExBtnAll) {
                OnSelectAll(true);
            } else if (id == kIdExBtnNone) {
                OnSelectAll(false);
            } else if (id == kIdExBtnBrowse) {
                OnBrowseExtractOutput();
            } else if (id == kIdExBtnStart) {
                OnStartExtract();
            } else if (id == kIdExBtnCancel) {
                OnCancel();
            }
            return 0;
        }
        case kMsgLog: {
            std::unique_ptr<LogPayload> payload(reinterpret_cast<LogPayload*>(lParam));
            if (payload) {
                AppendLog(payload->text, payload->tag);
            }
            return 0;
        }
        case kMsgStatus: {
            std::unique_ptr<std::wstring> payload(reinterpret_cast<std::wstring*>(lParam));
            if (payload) {
                SetStatus(*payload);
            }
            return 0;
        }
        case kMsgProgress: {
            std::unique_ptr<ProgressPayload> payload(reinterpret_cast<ProgressPayload*>(lParam));
            if (payload) {
                SetProgress(payload->value, payload->maximum);
            }
            return 0;
        }
        case kMsgDone: {
            std::unique_ptr<DonePayload> payload(reinterpret_cast<DonePayload*>(lParam));
            if (payload) {
                OnWorkerDone(payload->folders, payload->processed, payload->errors,
                             payload->cancelled);
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
        case WM_TIMER:
            if (wParam == kTimerClose) {
                if (!running_) {
                    KillTimer(hwnd_, kTimerClose);
                    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                }
            }
            return 0;
        case WM_CLOSE:
            if (running_) {
                if (!cancelRequested_) {
                    cancelRequested_ = true;
                    cancel_.Set();
                    AppendLog(L"已请求取消，当前文件夹结束后可关闭窗口。", 1);
                }
                SetTimer(hwnd_, kTimerClose, 500, nullptr);
                return 0;
            }
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            if (running_) {
                cancel_.Set();
                if (worker_.joinable()) {
                    worker_.join();
                }
                running_ = false;
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void MainWindow::RecreateFonts() {
    if (fontUi_ != nullptr) {
        DeleteObject(fontUi_);
        fontUi_ = nullptr;
    }
    if (fontBold_ != nullptr) {
        DeleteObject(fontBold_);
        fontBold_ = nullptr;
    }
    NONCLIENTMETRICSW metrics = {sizeof(NONCLIENTMETRICSW)};
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
        metrics.lfMessageFont.lfHeight = -ScaleDpi(12, dpi_);
        wcsncpy(metrics.lfMessageFont.lfFaceName, L"Microsoft YaHei UI",
                std::size(metrics.lfMessageFont.lfFaceName) - 1);
        fontUi_ = CreateFontIndirectW(&metrics.lfMessageFont);
        metrics.lfMessageFont.lfWeight = FW_BOLD;
        fontBold_ = CreateFontIndirectW(&metrics.lfMessageFont);
    }
}

void MainWindow::RefreshAll() {
    Layout();
    // 逐层失效并同步绘制：父窗口带 WS_CLIPCHILDREN，只对顶层 RedrawWindow 不会擦除
    // 页面容器或列表控件旧位置残留的边框，因此对每一层分别失效再刷新。
    InvalidateRect(hwnd_, nullptr, TRUE);
    InvalidateRect(hPageBackup_, nullptr, TRUE);
    InvalidateRect(hPageExtract_, nullptr, TRUE);
    InvalidateRect(hGroup_, nullptr, TRUE);
    InvalidateRect(hExGroup_, nullptr, TRUE);
    InvalidateRect(hList_, nullptr, TRUE);
    InvalidateRect(hExList_, nullptr, TRUE);
    UpdateWindow(hwnd_);
    UpdateWindow(hPageBackup_);
    UpdateWindow(hPageExtract_);
    UpdateWindow(hGroup_);
    UpdateWindow(hExGroup_);
    UpdateWindow(hList_);
    UpdateWindow(hExList_);
}

bool MainWindow::OnCreate() {
    dpi_ = GetDpiForHwndCompat(hwnd_);
    RecreateFonts();
    CreateControls();
    ApplyFonts();
    Layout();
    SetStatus(L"就绪。");
    return true;
}

void MainWindow::CreateControls() {
    auto create = [&](HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style,
                      DWORD exStyle, int id) {
        return CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                               parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                               instance_, nullptr);
    };

    hTab_ = create(hwnd_, WC_TABCONTROLW, L"", WS_TABSTOP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0,
                   kIdTab);
    TCITEMW tabItem = {0};
    tabItem.mask = TCIF_TEXT;
    tabItem.pszText = const_cast<wchar_t*>(L"备份");
    TabCtrl_InsertItem(hTab_, 0, &tabItem);
    tabItem.pszText = const_cast<wchar_t*>(L"解包");
    TabCtrl_InsertItem(hTab_, 1, &tabItem);
    TabCtrl_SetCurSel(hTab_, 0);

    hPageBackup_ = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"",
                                   WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0,
                                   10, 10, hwnd_,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPageBackup)),
                                   instance_, nullptr);
    hPageExtract_ = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"",
                                    WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 10, 10,
                                    hwnd_,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPageExtract)),
                                    instance_, nullptr);

    // ---------------------------- 备份页 ----------------------------
    hGroup_ = create(hPageBackup_, kGroupClass, L"待备份文件夹（每个文件夹生成一个 tar 归档）",
                     WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_CONTROLPARENT, kIdGroup);
    hBtnAdd_ = create(hGroup_, L"BUTTON", L"添加文件夹…", BS_PUSHBUTTON, 0, kIdBtnAdd);
    hBtnRemove_ = create(hGroup_, L"BUTTON", L"移除选中", BS_PUSHBUTTON, 0, kIdBtnRemove);
    hBtnAll_ = create(hGroup_, L"BUTTON", L"全选", BS_PUSHBUTTON, 0, kIdBtnAll);
    hBtnNone_ = create(hGroup_, L"BUTTON", L"全不选", BS_PUSHBUTTON, 0, kIdBtnNone);

    hList_ = create(hGroup_, WC_LISTVIEWW, L"",
                    WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
                    WS_EX_CLIENTEDGE, kIdList);
    ListView_SetExtendedListViewStyle(hList_, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
    LVCOLUMNW column = {0};
    column.mask = LVCF_WIDTH | LVCF_TEXT;
    column.cx = 400;
    column.pszText = const_cast<wchar_t*>(L"");
    ListView_InsertColumn(hList_, 0, &column);

    hLblOutput_ = create(hPageBackup_, L"STATIC", L"输出目录", SS_LEFT | SS_NOPREFIX, 0,
                         kIdLblOutput);
    hEditOutput_ = create(hPageBackup_, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                          WS_EX_CLIENTEDGE, kIdEditOutput);
    hBtnBrowse_ = create(hPageBackup_, L"BUTTON", L"浏览…", BS_PUSHBUTTON, 0, kIdBtnBrowse);

    hLblCompress_ = create(hPageBackup_, L"STATIC", L"压缩", SS_LEFT | SS_NOPREFIX, 0, kIdLblCompress);
    hCombo_ = create(hPageBackup_, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0,
                     kIdCombo);
    SendMessageW(hCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"无"));
    SendMessageW(hCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"gzip"));
    SendMessageW(hCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"zstd"));
    SendMessageW(hCombo_, CB_SETCURSEL, 0, 0);

    hChkVerify_ = create(hPageBackup_, L"BUTTON", L"打包后校验（整档SHA256 + 条目比对）",
                         BS_AUTOCHECKBOX, WS_TABSTOP, kIdChkVerify);
    SendMessageW(hChkVerify_, BM_SETCHECK, BST_CHECKED, 0);

    hBtnStart_ = create(hPageBackup_, L"BUTTON", L"开始备份", BS_DEFPUSHBUTTON | WS_TABSTOP, 0,
                        kIdBtnStart);
    hBtnCancel_ = create(hPageBackup_, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0,
                         kIdBtnCancel);
    EnableWindow(hBtnCancel_, FALSE);

    // ---------------------------- 解包页 ----------------------------
    hExGroup_ = create(hPageExtract_, kGroupClass,
                       L"待解包归档（每个归档解包到目标目录下的同名子文件夹）",
                       WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_CONTROLPARENT, kIdExGroup);
    hExBtnAdd_ = create(hExGroup_, L"BUTTON", L"添加归档…", BS_PUSHBUTTON, 0, kIdExBtnAdd);
    hExBtnRemove_ =
        create(hExGroup_, L"BUTTON", L"移除选中", BS_PUSHBUTTON, 0, kIdExBtnRemove);
    hExBtnAll_ = create(hExGroup_, L"BUTTON", L"全选", BS_PUSHBUTTON, 0, kIdExBtnAll);
    hExBtnNone_ = create(hExGroup_, L"BUTTON", L"全不选", BS_PUSHBUTTON, 0, kIdExBtnNone);

    hExList_ = create(hExGroup_, WC_LISTVIEWW, L"",
                      WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_NOCOLUMNHEADER |
                          LVS_SHOWSELALWAYS,
                      WS_EX_CLIENTEDGE, kIdExList);
    ListView_SetExtendedListViewStyle(hExList_, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
    LVCOLUMNW exColumn = {0};
    exColumn.mask = LVCF_WIDTH | LVCF_TEXT;
    exColumn.cx = 400;
    exColumn.pszText = const_cast<wchar_t*>(L"");
    ListView_InsertColumn(hExList_, 0, &exColumn);

    hExLblOutput_ = create(hPageExtract_, L"STATIC", L"目标目录", SS_LEFT | SS_NOPREFIX, 0,
                           kIdExLblOutput);
    hExEditOutput_ = create(hPageExtract_, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                            WS_EX_CLIENTEDGE, kIdExEditOutput);
    hExBtnBrowse_ = create(hPageExtract_, L"BUTTON", L"浏览…", BS_PUSHBUTTON, 0, kIdExBtnBrowse);

    hExChkVerify_ = create(hPageExtract_, L"BUTTON", L"解压后校验（找不到 .mf 校验清单时跳过）",
                           BS_AUTOCHECKBOX, WS_TABSTOP, kIdExChkVerify);
    SendMessageW(hExChkVerify_, BM_SETCHECK, BST_CHECKED, 0);

    hExBtnStart_ = create(hPageExtract_, L"BUTTON", L"开始解包", BS_DEFPUSHBUTTON | WS_TABSTOP, 0,
                          kIdExBtnStart);
    hExBtnCancel_ = create(hPageExtract_, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0,
                           kIdExBtnCancel);
    EnableWindow(hExBtnCancel_, FALSE);

    // ---------------------------- 共享底部 ----------------------------
    hProgress_ = create(hwnd_, PROGRESS_CLASSW, L"", PBS_SMOOTH, 0, kIdProgress);
    SendMessageW(hProgress_, PBM_SETRANGE32, 0, 1000);
    SendMessageW(hProgress_, PBM_SETPOS, 0, 0);

    hStatus_ = create(hwnd_, L"STATIC", L"就绪。", SS_LEFT | SS_NOPREFIX, 0, kIdStatus);

    hLog_ = create(hwnd_, MSFTEDIT_CLASS, L"",
                   WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_LEFT,
                   WS_EX_CLIENTEDGE, kIdLog);
    SendMessageW(hLog_, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);
}

void MainWindow::ApplyFonts() {
    HWND controls[] = {hTab_,
                       hGroup_,
                       hBtnAdd_,
                       hBtnRemove_,
                       hBtnAll_,
                       hBtnNone_,
                       hList_,
                       hLblOutput_,
                       hEditOutput_,
                       hBtnBrowse_,
                       hLblCompress_,
                       hCombo_,
                       hChkVerify_,
                       hBtnStart_,
                       hBtnCancel_,
                       hExGroup_,
                       hExBtnAdd_,
                       hExBtnRemove_,
                       hExBtnAll_,
                       hExBtnNone_,
                       hExList_,
                       hExLblOutput_,
                       hExEditOutput_,
                       hExBtnBrowse_,
                       hExChkVerify_,
                       hExBtnStart_,
                       hExBtnCancel_,
                       hStatus_,
                       hLog_};
    for (HWND control : controls) {
        if (control != nullptr) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(fontUi_), TRUE);
        }
    }
    if (hBtnStart_ != nullptr && fontBold_ != nullptr) {
        SendMessageW(hBtnStart_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBold_), TRUE);
    }
    if (hExBtnStart_ != nullptr && fontBold_ != nullptr) {
        SendMessageW(hExBtnStart_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBold_), TRUE);
    }
    if (hLog_ != nullptr) {
        CHARFORMAT2W format = {0};
        format.cbSize = sizeof(format);
        format.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
        format.yHeight = 200;
        format.crTextColor = RGB(30, 30, 30);
        wcsncpy(format.szFaceName, L"Microsoft YaHei UI", std::size(format.szFaceName) - 1);
        SendMessageW(hLog_, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&format));
    }
}

void MainWindow::OnTabChanged() {
    if (hTab_ == nullptr || hPageBackup_ == nullptr || hPageExtract_ == nullptr) {
        return;
    }
    int selection = TabCtrl_GetCurSel(hTab_);
    ShowWindow(hPageBackup_, selection == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(hPageExtract_, selection == 1 ? SW_SHOW : SW_HIDE);
    Layout();
}

void MainWindow::Layout() {
    if (hwnd_ == nullptr || hTab_ == nullptr) {
        return;
    }
    RECT client;
    GetClientRect(hwnd_, &client);
    const int dpi = dpi_;
    auto S = [dpi](int value) { return ScaleDpi(value, dpi); };

    const int margin = S(12);
    const int width = client.right - margin * 2;
    int logHeight = std::max<int>(S(110), static_cast<int>(client.bottom * 28 / 100));
    const int bottomBlock = S(8) + S(18) + S(4) + S(20) + S(6) + logHeight;
    int tabHeight = client.bottom - margin * 2 - bottomBlock;
    if (tabHeight < S(220)) {
        tabHeight = S(220);
    }
    SetWindowPos(hTab_, nullptr, margin, margin, width, tabHeight, SWP_NOZORDER);

    RECT display = {0, 0, width, tabHeight};
    TabCtrl_AdjustRect(hTab_, FALSE, &display);
    MapWindowPoints(hTab_, hwnd_, reinterpret_cast<POINT*>(&display), 2);
    const int padX = S(8);
    const int pageX = display.left + padX;
    const int pageY = display.top + S(8);
    const int pageW = std::max<int>(S(100), display.right - display.left - padX * 2);
    const int pageH = std::max<int>(S(100), display.bottom - display.top - S(16));
    SetWindowPos(hPageBackup_, nullptr, pageX, pageY, pageW, pageH, SWP_NOZORDER);
    SetWindowPos(hPageExtract_, nullptr, pageX, pageY, pageW, pageH, SWP_NOZORDER);
    // 页面窗口必须位于标签控件之上，否则会被标签控件的空白内容区遮挡。
    HWND activePage = TabCtrl_GetCurSel(hTab_) == 1 ? hPageExtract_ : hPageBackup_;
    SetWindowPos(activePage, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    LayoutBackupPage();
    LayoutExtractPage();

    int y = margin + tabHeight + S(8);
    SetWindowPos(hProgress_, nullptr, margin, y, width, S(18), SWP_NOZORDER);
    y += S(18) + S(4);
    SetWindowPos(hStatus_, nullptr, margin, y, width, S(20), SWP_NOZORDER);
    y += S(20) + S(6);
    int logH = client.bottom - y - margin;
    if (logH < S(60)) {
        logH = S(60);
    }
    SetWindowPos(hLog_, nullptr, margin, y, width, logH, SWP_NOZORDER);
}

void MainWindow::LayoutBackupPage() {
    if (hPageBackup_ == nullptr || hList_ == nullptr) {
        return;
    }
    RECT client;
    GetClientRect(hPageBackup_, &client);
    const int dpi = dpi_;
    auto S = [dpi](int value) { return ScaleDpi(value, dpi); };
    const int width = client.right;
    const int height = client.bottom;
    const int below = S(8) + S(28) + S(6) + S(24) + S(6) + S(38);
    int groupHeight = height - below;
    if (groupHeight < S(140)) {
        groupHeight = S(140);
    }
    int y = 0;
    SetWindowPos(hGroup_, nullptr, 0, y, width, groupHeight, SWP_NOZORDER);

    const int innerX = S(10);
    int buttonY = y + S(22);
    const int buttonH = S(28);
    int x = innerX;
    SetWindowPos(hBtnAdd_, nullptr, x, buttonY, S(150), buttonH, SWP_NOZORDER);
    x += S(158);
    SetWindowPos(hBtnRemove_, nullptr, x, buttonY, S(96), buttonH, SWP_NOZORDER);
    x += S(104);
    SetWindowPos(hBtnAll_, nullptr, x, buttonY, S(64), buttonH, SWP_NOZORDER);
    x += S(72);
    SetWindowPos(hBtnNone_, nullptr, x, buttonY, S(70), buttonH, SWP_NOZORDER);

    int listY = buttonY + buttonH + S(10);
    int listHeight = groupHeight - (listY - y) - S(10);
    if (listHeight < S(60)) {
        listHeight = S(60);
    }
    SetWindowPos(hList_, nullptr, innerX, listY, width - S(20), listHeight, SWP_NOZORDER);
    ListView_SetColumnWidth(hList_, 0, width - S(40));

    y += groupHeight + S(8);
    SetWindowPos(hLblOutput_, nullptr, 0, y + S(5), S(60), S(20), SWP_NOZORDER);
    int editX = S(64);
    int browseW = S(88);
    int editW = width - editX - browseW - S(8);
    SetWindowPos(hEditOutput_, nullptr, editX, y, editW, S(28), SWP_NOZORDER);
    SetWindowPos(hBtnBrowse_, nullptr, editX + editW + S(8), y, browseW, S(28), SWP_NOZORDER);

    y += S(28) + S(6);
    SetWindowPos(hLblCompress_, nullptr, 0, y + S(2), S(40), S(20), SWP_NOZORDER);
    SetWindowPos(hCombo_, nullptr, S(44), y, S(100), S(240), SWP_NOZORDER);
    SetWindowPos(hChkVerify_, nullptr, S(160), y, width - S(160), S(22), SWP_NOZORDER);

    y += S(24) + S(6);
    SetWindowPos(hBtnStart_, nullptr, 0, y, S(130), S(38), SWP_NOZORDER);
    SetWindowPos(hBtnCancel_, nullptr, S(140), y, S(90), S(38), SWP_NOZORDER);
}

void MainWindow::LayoutExtractPage() {
    if (hPageExtract_ == nullptr || hExList_ == nullptr) {
        return;
    }
    RECT client;
    GetClientRect(hPageExtract_, &client);
    const int dpi = dpi_;
    auto S = [dpi](int value) { return ScaleDpi(value, dpi); };
    const int width = client.right;
    const int height = client.bottom;
    const int below = S(8) + S(28) + S(8) + S(24) + S(8) + S(38);
    int groupHeight = height - below;
    if (groupHeight < S(140)) {
        groupHeight = S(140);
    }
    int y = 0;
    SetWindowPos(hExGroup_, nullptr, 0, y, width, groupHeight, SWP_NOZORDER);

    const int innerX = S(10);
    int buttonY = y + S(22);
    const int buttonH = S(28);
    int x = innerX;
    SetWindowPos(hExBtnAdd_, nullptr, x, buttonY, S(150), buttonH, SWP_NOZORDER);
    x += S(158);
    SetWindowPos(hExBtnRemove_, nullptr, x, buttonY, S(96), buttonH, SWP_NOZORDER);
    x += S(104);
    SetWindowPos(hExBtnAll_, nullptr, x, buttonY, S(64), buttonH, SWP_NOZORDER);
    x += S(72);
    SetWindowPos(hExBtnNone_, nullptr, x, buttonY, S(70), buttonH, SWP_NOZORDER);

    int listY = buttonY + buttonH + S(10);
    int listHeight = groupHeight - (listY - y) - S(10);
    if (listHeight < S(60)) {
        listHeight = S(60);
    }
    SetWindowPos(hExList_, nullptr, innerX, listY, width - S(20), listHeight, SWP_NOZORDER);
    ListView_SetColumnWidth(hExList_, 0, width - S(40));

    y += groupHeight + S(8);
    SetWindowPos(hExLblOutput_, nullptr, 0, y + S(5), S(60), S(20), SWP_NOZORDER);
    const int editX = S(64);
    const int browseW = S(88);
    const int editW = width - editX - browseW - S(8);
    SetWindowPos(hExEditOutput_, nullptr, editX, y, editW, S(28), SWP_NOZORDER);
    SetWindowPos(hExBtnBrowse_, nullptr, editX + editW + S(8), y, browseW, S(28), SWP_NOZORDER);

    y += S(28) + S(8);
    SetWindowPos(hExChkVerify_, nullptr, 0, y, width, S(22), SWP_NOZORDER);

    y += S(24) + S(8);
    SetWindowPos(hExBtnStart_, nullptr, 0, y, S(130), S(38), SWP_NOZORDER);
    SetWindowPos(hExBtnCancel_, nullptr, S(140), y, S(90), S(38), SWP_NOZORDER);
}

void MainWindow::AppendLog(const std::wstring& text, int tag) {
    if (hLog_ == nullptr) {
        return;
    }
    if (++logLines_ > 10000) {
        SetWindowTextW(hLog_, L"");
        logLines_ = 1;
    }
    COLORREF color = RGB(30, 30, 30);
    if (tag == 1) {
        color = RGB(191, 132, 11);
    } else if (tag == 2) {
        color = RGB(198, 40, 40);
    } else if (tag == 3) {
        color = RGB(26, 125, 26);
    }
    int length = GetWindowTextLengthW(hLog_);
    SendMessageW(hLog_, EM_SETSEL, static_cast<WPARAM>(length), static_cast<LPARAM>(length));
    CHARFORMAT2W format = {0};
    format.cbSize = sizeof(format);
    format.dwMask = CFM_COLOR;
    format.crTextColor = color;
    SendMessageW(hLog_, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&format));
    std::wstring line = text + L"\r\n";
    SendMessageW(hLog_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
    SendMessageW(hLog_, EM_SCROLLCARET, 0, 0);
}

void MainWindow::SetStatus(const std::wstring& text) {
    if (hStatus_ != nullptr) {
        SetWindowTextW(hStatus_, text.c_str());
    }
}

void MainWindow::SetProgress(uint64_t value, uint64_t maximum) {
    if (hProgress_ == nullptr) {
        return;
    }
    SendMessageW(hProgress_, PBM_SETPOS, static_cast<WPARAM>(ProgressUnits(value, maximum)), 0);
}

void MainWindow::SetRunning(bool running) {
    HWND controls[] = {hBtnStart_,      hList_,         hBtnAdd_,        hBtnRemove_,
                       hBtnAll_,        hBtnNone_,      hBtnBrowse_,     hEditOutput_,
                       hCombo_,         hChkVerify_,    hExBtnStart_,    hExList_,
                       hExBtnAdd_,      hExBtnRemove_,  hExBtnAll_,      hExBtnNone_,
                       hExBtnBrowse_,   hExEditOutput_, hExChkVerify_,   hTab_};
    for (HWND control : controls) {
        EnableWindow(control, !running);
    }
    EnableWindow(hBtnCancel_, running);
    EnableWindow(hExBtnCancel_, running);
}

namespace {

bool ListHasItem(HWND list, const std::wstring& path) {
    std::wstring key = PathKey(path);
    int count = ListView_GetItemCount(list);
    wchar_t buffer[32768];
    for (int i = 0; i < count; ++i) {
        LVITEMW item = {0};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.pszText = buffer;
        item.cchTextMax = static_cast<int>(std::size(buffer));
        if (ListView_GetItem(list, &item)) {
            if (PathKey(buffer) == key) {
                return true;
            }
        }
    }
    return false;
}

std::vector<std::wstring> ListCheckedItems(HWND list) {
    std::vector<std::wstring> items;
    int count = ListView_GetItemCount(list);
    wchar_t buffer[32768];
    for (int i = 0; i < count; ++i) {
        LVITEMW item = {0};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.pszText = buffer;
        item.cchTextMax = static_cast<int>(std::size(buffer));
        if (!ListView_GetItem(list, &item)) {
            continue;
        }
        if (ListView_GetCheckState(list, i) != 0) {
            items.emplace_back(buffer);
        }
    }
    return items;
}

void RemoveSelectedFrom(HWND list) {
    std::vector<int> rows;
    int index = -1;
    for (;;) {
        index = ListView_GetNextItem(list, index, LVNI_SELECTED);
        if (index < 0) {
            break;
        }
        rows.push_back(index);
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows) {
        ListView_DeleteItem(list, row);
    }
}

void SetAllCheckState(HWND list, bool checked) {
    int count = ListView_GetItemCount(list);
    for (int i = 0; i < count; ++i) {
        ListView_SetCheckState(list, i, checked ? TRUE : FALSE);
    }
}

}  // namespace

void MainWindow::OnAddFolder() {
    std::vector<std::wstring> folders = PickFolders(hwnd_, lastDir_);
    if (folders.empty()) {
        return;
    }
    lastDir_ = folders.front();
    int added = 0;
    int skipped = 0;
    for (const auto& folder : folders) {
        if (ListHasItem(hList_, folder)) {
            ++skipped;
            continue;
        }
        int index = ListView_GetItemCount(hList_);
        LVITEMW item = {0};
        item.mask = LVIF_TEXT;
        item.iItem = index;
        item.pszText = const_cast<wchar_t*>(folder.c_str());
        if (ListView_InsertItem(hList_, &item) >= 0) {
            ListView_SetCheckState(hList_, index, TRUE);
            ++added;
        }
    }
    if (added == 0) {
        MessageBoxW(hwnd_, L"所选文件夹均已在列表中。", L"提示", MB_OK | MB_ICONINFORMATION);
    } else if (skipped > 0) {
        MessageBoxW(hwnd_,
                    (L"已添加 " + std::to_wstring(added) + L" 个文件夹，" +
                     std::to_wstring(skipped) + L" 个重复项已跳过。")
                        .c_str(),
                    L"提示", MB_OK | MB_ICONINFORMATION);
    }
}

void MainWindow::OnRemoveSelected() {
    HWND list = TabCtrl_GetCurSel(hTab_) == 1 ? hExList_ : hList_;
    RemoveSelectedFrom(list);
}

void MainWindow::OnSelectAll(bool checked) {
    HWND list = TabCtrl_GetCurSel(hTab_) == 1 ? hExList_ : hList_;
    SetAllCheckState(list, checked);
}

void MainWindow::OnBrowseOutput() {
    std::wstring folder = PickSingleFolder(hwnd_, lastOutDir_);
    if (!folder.empty()) {
        lastOutDir_ = folder;
        SetWindowTextW(hEditOutput_, folder.c_str());
    }
}

void MainWindow::OnAddArchive() {
    std::vector<std::wstring> archives = PickArchiveFiles(hwnd_, lastArchiveDir_);
    if (archives.empty()) {
        return;
    }
    size_t slash = archives.front().find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        lastArchiveDir_ = archives.front().substr(0, slash);
    }
    int added = 0;
    int skipped = 0;
    for (const auto& archive : archives) {
        if (ListHasItem(hExList_, archive)) {
            ++skipped;
            continue;
        }
        int index = ListView_GetItemCount(hExList_);
        LVITEMW item = {0};
        item.mask = LVIF_TEXT;
        item.iItem = index;
        item.pszText = const_cast<wchar_t*>(archive.c_str());
        if (ListView_InsertItem(hExList_, &item) >= 0) {
            ListView_SetCheckState(hExList_, index, TRUE);
            ++added;
        }
    }
    if (added == 0) {
        MessageBoxW(hwnd_, L"所选归档均已在列表中。", L"提示", MB_OK | MB_ICONINFORMATION);
    } else if (skipped > 0) {
        MessageBoxW(hwnd_,
                    (L"已添加 " + std::to_wstring(added) + L" 个归档，" +
                     std::to_wstring(skipped) + L" 个重复项已跳过。")
                        .c_str(),
                    L"提示", MB_OK | MB_ICONINFORMATION);
    }
}

void MainWindow::OnBrowseExtractOutput() {
    std::wstring folder = PickSingleFolder(hwnd_, lastExtractDir_, L"选择解包目标目录");
    if (!folder.empty()) {
        lastExtractDir_ = folder;
        SetWindowTextW(hExEditOutput_, folder.c_str());
    }
}

void MainWindow::OnCancel() {
    if (running_) {
        cancel_.Set();
        SetStatus(L"正在取消…");
    }
}

void MainWindow::OnStart() {
    if (running_) {
        return;
    }
    std::vector<std::wstring> folders = ListCheckedItems(hList_);
    wchar_t buffer[32768] = {0};
    GetWindowTextW(hEditOutput_, buffer, static_cast<int>(std::size(buffer)));
    std::wstring outDir = Trim(buffer);

    if (folders.empty()) {
        MessageBoxW(hwnd_, L"请先添加并勾选要备份的文件夹。", L"提示", MB_OK | MB_ICONWARNING);
        return;
    }
    if (outDir.empty() || !DirectoryExists(outDir)) {
        MessageBoxW(hwnd_, L"请选择有效的输出目录。", L"提示", MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring missing;
    for (const auto& folder : folders) {
        if (!DirectoryExists(folder)) {
            missing += folder + L"\n";
        }
    }
    if (!missing.empty()) {
        MessageBoxW(hwnd_, (L"以下文件夹已不存在或无法访问：\n" + missing).c_str(), L"提示",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    bool insideWarning = false;
    for (const auto& folder : folders) {
        if (IsInside(outDir, folder)) {
            insideWarning = true;
            break;
        }
    }
    if (insideWarning) {
        int ret = MessageBoxW(hwnd_,
                              L"输出目录位于被备份的文件夹内部，已自动跳过归档自身。是否继续？",
                              L"提醒", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (ret != IDYES) {
            return;
        }
    }

    int compressionIndex = static_cast<int>(SendMessageW(hCombo_, CB_GETCURSEL, 0, 0));
    Compression compression = Compression::None;
    if (compressionIndex == 1) {
        compression = Compression::Gzip;
    } else if (compressionIndex == 2) {
        compression = Compression::Zstd;
    }
    bool verify = SendMessageW(hChkVerify_, BM_GETCHECK, 0, 0) == BST_CHECKED;

    lastOutDir_ = outDir;
    cancelRequested_ = false;
    cancel_.Reset();
    running_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
    SetRunning(true);
    SendMessageW(hProgress_, PBM_SETPOS, 0, 0);
    AppendLog(L"开始备份：" + std::to_wstring(folders.size()) + L" 个文件夹 → " + outDir, 3);
    SetStatus(L"正在准备…");
    worker_ = std::thread([this, folders, outDir, compression, verify]() {
        RunWorker(folders, outDir, compression, verify);
    });
}

void MainWindow::OnStartExtract() {
    if (running_) {
        return;
    }
    std::vector<std::wstring> archives = ListCheckedItems(hExList_);
    wchar_t buffer[32768] = {0};
    GetWindowTextW(hExEditOutput_, buffer, static_cast<int>(std::size(buffer)));
    std::wstring outDir = Trim(buffer);

    if (archives.empty()) {
        MessageBoxW(hwnd_, L"请先添加并勾选要解包的归档。", L"提示", MB_OK | MB_ICONWARNING);
        return;
    }
    if (outDir.empty() || !DirectoryExists(outDir)) {
        MessageBoxW(hwnd_, L"请选择有效的目标目录。", L"提示", MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring missing;
    for (const auto& archive : archives) {
        if (!PathExists(archive)) {
            missing += archive + L"\n";
        }
    }
    if (!missing.empty()) {
        MessageBoxW(hwnd_, (L"以下归档已不存在或无法访问：\n" + missing).c_str(), L"提示",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring existing;
    for (const auto& archive : archives) {
        std::wstring dest = outDir + L"\\" + ArchiveBaseName(archive);
        if (DirectoryHasEntries(dest)) {
            existing += dest + L"\n";
        }
    }
    if (!existing.empty()) {
        int ret = MessageBoxW(
            hwnd_,
            (L"以下目标文件夹已存在，继续将覆盖其中的同名文件：\n" + existing + L"\n是否继续？")
                .c_str(),
            L"提醒", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (ret != IDYES) {
            return;
        }
    }
    bool verify = SendMessageW(hExChkVerify_, BM_GETCHECK, 0, 0) == BST_CHECKED;

    lastExtractDir_ = outDir;
    cancelRequested_ = false;
    cancel_.Reset();
    running_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
    SetRunning(true);
    SendMessageW(hProgress_, PBM_SETPOS, 0, 0);
    AppendLog(L"开始解包：" + std::to_wstring(archives.size()) + L" 个归档 → " + outDir, 3);
    SetStatus(L"正在准备…");
    worker_ = std::thread([this, archives, outDir, verify]() {
        RunUnpackWorker(archives, outDir, verify);
    });
}

void MainWindow::RunUnpackWorker(std::vector<std::wstring> archives, std::wstring outDir,
                                 bool verify) {
    int errors = 0;
    int processed = 0;
    const int total = static_cast<int>(archives.size());
    HWND hwnd = hwnd_;

    try {
        for (int i = 0; i < total; ++i) {
            if (cancel_.IsSet()) {
                break;
            }
            const std::wstring& archive = archives[static_cast<size_t>(i)];
            std::wstring name = BaseName(archive);
            std::wstring destDir = outDir + L"\\" + ArchiveBaseName(archive);
            std::wstring tagPrefix = L"[" + std::to_wstring(i + 1) + L"/" +
                                     std::to_wstring(total) + L"] ";
            PostStatus(hwnd, tagPrefix + L"解包 " + name + L" …");
            try {
                uint64_t archiveSize = FileSizeOf(archive);
                PostProgress(hwnd, 0, std::max<uint64_t>(archiveSize, 1));
                ExtractOutcome outcome =
                    ExtractArchive(archive, destDir, verify, cancel_,
                                   [hwnd](uint64_t pos, uint64_t max) {
                                       PostProgress(hwnd, pos, max);
                                   });
                int tag = (outcome.issues.empty() && outcome.warnings.empty()) ? 3 : 1;
                PostLog(hwnd,
                        L"解包完成 " + name + L"：" + std::to_wstring(outcome.files) +
                            L" 文件 / " + HumanBytes(outcome.bytes) + L" / " +
                            std::to_wstring(outcome.warnings.size()) + L" 个警告",
                        tag);
                int shownWarn = 0;
                for (const auto& warning : outcome.warnings) {
                    if (shownWarn++ >= 50) {
                        PostLog(hwnd, L"    … 共 " + std::to_wstring(outcome.warnings.size()) +
                                          L" 个警告，仅显示前 50",
                                1);
                        break;
                    }
                    PostLog(hwnd,
                            L"    - [" + Utf8ToWide(warning.kind) + L"] " +
                                Utf8ToWide(warning.arc) + L"：" + Utf8ToWide(warning.message),
                            1);
                }
                if (outcome.verifySkipped) {
                    PostLog(hwnd, L"未找到校验清单，跳过校验：" + name, 0);
                } else if (outcome.verified) {
                    int verifyTag = outcome.issues.empty() ? 3 : 1;
                    PostLog(hwnd,
                            L"校验完成 " + name + L"：比对 " +
                                std::to_wstring(outcome.verifiedEntries) + L" 条目 / " +
                                std::to_wstring(outcome.issues.size()) + L" 处不符",
                            verifyTag);
                    errors += static_cast<int>(outcome.issues.size());
                    int shownIssues = 0;
                    for (const auto& issue : outcome.issues) {
                        if (shownIssues++ >= 50) {
                            PostLog(hwnd, L"    … 共 " +
                                              std::to_wstring(outcome.issues.size()) +
                                              L" 处，仅显示前 50",
                                    1);
                            break;
                        }
                        PostLog(hwnd,
                                L"    - [" + Utf8ToWide(issue.kind) + L"] " +
                                    Utf8ToWide(issue.arc) + L"：" + Utf8ToWide(issue.message),
                                1);
                    }
                }
                ++processed;
            } catch (const Cancelled&) {
                PostLog(hwnd, L"已取消，已解出的文件保留在: " + destDir, 2);
                break;
            } catch (const std::exception& e) {
                PostLog(hwnd, L"解包失败 " + name + L"：" + Utf8ToWide(e.what()), 2);
                ++errors;
                ++processed;
                continue;
            }
        }
    } catch (const std::exception& e) {
        ++errors;
        PostLog(hwnd, L"任务异常：" + Utf8ToWide(e.what()), 2);
    } catch (const Cancelled&) {
        PostLog(hwnd, L"任务已取消。", 1);
    }

    PostMessageW(hwnd, kMsgDone, 0,
                 reinterpret_cast<LPARAM>(new DonePayload{total, processed, errors,
                                                          cancel_.IsSet()}));
}

void MainWindow::RunWorker(std::vector<std::wstring> folders, std::wstring outDir,
                           Compression compression, bool verify) {
    int errors = 0;
    int processed = 0;
    const int total = static_cast<int>(folders.size());
    HWND hwnd = hwnd_;

    try {
        for (int i = 0; i < total; ++i) {
            if (cancel_.IsSet()) {
                break;
            }
            const std::wstring& folder = folders[static_cast<size_t>(i)];
            std::wstring name = BaseName(folder);
            std::wstring tarName;
            try {
                tarName = UniqueTarName(outDir, name, compression);
            } catch (const std::exception& e) {
                PostLog(hwnd, Utf8ToWide(e.what()), 2);
                ++errors;
                ++processed;
                continue;
            }
            std::wstring tarPath = outDir + L"\\" + tarName;
            std::wstring manifestPath = ManifestPathFor(tarPath);
            std::wstring tagPrefix = L"[" + std::to_wstring(i + 1) + L"/" +
                                     std::to_wstring(total) + L"] ";
            PostStatus(hwnd, tagPrefix + L"打包 " + name + L" …");
            try {
                uint64_t totalFiles = CountFiles(folder, tarPath);
                uint64_t progressTotal = std::max<uint64_t>(totalFiles, 1);
                PostProgress(hwnd, 0, progressTotal);
                PackOutcome packed = PackFolder(
                    folder, tarPath, compression, tarPath, cancel_,
                    [hwnd, progressTotal](uint64_t done) {
                        PostProgress(hwnd, done, progressTotal);
                    });
                PostProgress(hwnd, progressTotal, progressTotal);
                std::wstring writeError;
                if (!WriteManifest(manifestPath, packed.manifest, writeError)) {
                    RemoveFileQuiet(tarPath);
                    RemoveFileQuiet(manifestPath);
                    PostLog(hwnd, L"写入清单失败 " + name + L"：" + writeError, 2);
                    ++errors;
                    ++processed;
                    continue;
                }
                int tag = packed.errors.empty() ? 3 : 1;
                PostLog(hwnd,
                        L"打包完成 " + name + L"：" + std::to_wstring(packed.files) + L" 文件 / " +
                            HumanBytes(packed.bytes) + L" / " +
                            std::to_wstring(packed.errors.size()) + L" 个失败",
                        tag);
                errors += static_cast<int>(packed.errors.size());
                int shown = 0;
                for (const auto& error : packed.errors) {
                    if (shown++ >= 50) {
                        PostLog(hwnd, L"    … 共 " + std::to_wstring(packed.errors.size()) +
                                          L" 个失败，仅显示前 50",
                                1);
                        break;
                    }
                    PostLog(hwnd, L"    - " + Utf8ToWide(error.arc) + L"：" +
                                      Utf8ToWide(error.message),
                            1);
                }

                if (verify && !cancel_.IsSet()) {
                    PostStatus(hwnd, tagPrefix + L"校验 " + name + L" …");
                    uint64_t archiveSize = FileSizeOf(tarPath);
                    uint64_t verifyTotal = std::max<uint64_t>(archiveSize, 1);
                    PostProgress(hwnd, 0, verifyTotal);
                    VerifyOutcome verified;
                    try {
                        verified = VerifyArchive(
                            tarPath, cancel_,
                            [hwnd](uint64_t pos, uint64_t max) { PostProgress(hwnd, pos, max); },
                            archiveSize);
                    } catch (const Cancelled&) {
                        PostLog(hwnd, L"校验中断 " + name, 1);
                        break;
                    } catch (const std::exception& e) {
                        PostLog(hwnd, L"校验出错 " + name + L"：" + Utf8ToWide(e.what()), 2);
                        ++errors;
                        ++processed;
                        continue;
                    }
                    PostProgress(hwnd, verifyTotal, verifyTotal);
                    int verifyTag = verified.issues.empty() ? 3 : 1;
                    PostLog(hwnd,
                            L"校验完成 " + name + L"：比对 " + std::to_wstring(verified.entries) +
                                L" 条目 / " + std::to_wstring(verified.issues.size()) + L" 处不符",
                            verifyTag);
                    errors += static_cast<int>(verified.issues.size());
                    int shownIssues = 0;
                    for (const auto& issue : verified.issues) {
                        if (shownIssues++ >= 50) {
                            PostLog(hwnd, L"    … 共 " +
                                              std::to_wstring(verified.issues.size()) +
                                              L" 处，仅显示前 50",
                                    1);
                            break;
                        }
                        PostLog(hwnd,
                                L"    - [" + Utf8ToWide(issue.kind) + L"] " +
                                    Utf8ToWide(issue.arc) + L"：" + Utf8ToWide(issue.message),
                                1);
                    }
                }
                ++processed;
            } catch (const Cancelled&) {
                RemoveFileQuiet(tarPath);
                RemoveFileQuiet(manifestPath);
                PostLog(hwnd, L"已取消，删除未完成归档: " + tarName, 2);
                break;
            } catch (const std::exception& e) {
                RemoveFileQuiet(tarPath);
                RemoveFileQuiet(manifestPath);
                PostLog(hwnd, L"打包失败 " + name + L"：" + Utf8ToWide(e.what()), 2);
                ++errors;
                ++processed;
                continue;
            }
        }
    } catch (const std::exception& e) {
        ++errors;
        PostLog(hwnd, L"任务异常：" + Utf8ToWide(e.what()), 2);
    } catch (const Cancelled&) {
        PostLog(hwnd, L"任务已取消。", 1);
    }

    PostMessageW(hwnd, kMsgDone, 0,
                 reinterpret_cast<LPARAM>(new DonePayload{total, processed, errors,
                                                          cancel_.IsSet()}));
}

void MainWindow::OnWorkerDone(int folders, int processed, int errors, bool cancelled) {
    if (worker_.joinable()) {
        worker_.join();
    }
    running_ = false;
    SetRunning(false);
    KillTimer(hwnd_, kTimerClose);
    SendMessageW(hProgress_, PBM_SETPOS, cancelled ? 0 : 1000, 0);
    std::wstring message = cancelled ? L"已取消。" : L"全部完成。";
    int tag = errors > 0 ? 1 : 3;
    AppendLog(message + L" 已处理 " + std::to_wstring(processed) + L"/" +
                  std::to_wstring(folders) + L" 项，错误/不符 " + std::to_wstring(errors) + L" 处。",
              tag);
    SetStatus(message);
    std::wstring body = message + L"\n错误/不符: " + std::to_wstring(errors);
    MessageBoxW(hwnd_, body.c_str(), L"完成", MB_OK | MB_ICONINFORMATION);
}

}  // namespace tb
