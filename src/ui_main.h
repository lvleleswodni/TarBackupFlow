#pragma once

// 主窗口：标签页（备份 / 解包），共享底部进度、状态与日志。

#include <windows.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "backup_core.h"

namespace tb {

class MainWindow {
public:
    int Run(int showCommand);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    bool OnCreate();
    void CreateControls();
    void Layout();
    void LayoutBackupPage();
    void LayoutExtractPage();
    void RecreateFonts();
    void RefreshAll();
    void ApplyFonts();

    void OnTabChanged();
    void OnAddFolder();
    void OnRemoveSelected();
    void OnSelectAll(bool checked);
    void OnBrowseOutput();
    void OnStart();
    void OnCancel();
    void OnAddArchive();
    void OnBrowseExtractOutput();
    void OnStartExtract();
    void OnWorkerDone(int folders, int processed, int errors, bool cancelled);
    void RunWorker(std::vector<std::wstring> folders, std::wstring outDir, Compression compression,
                   bool verify);
    void RunUnpackWorker(std::vector<std::wstring> archives, std::wstring outDir, bool verify);

    void AppendLog(const std::wstring& text, int tag);
    void SetStatus(const std::wstring& text);
    void SetProgress(uint64_t value, uint64_t maximum);
    void SetRunning(bool running);

    HWND hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;
    int dpi_ = 96;

    HWND hTab_ = nullptr;
    HWND hPageBackup_ = nullptr;
    HWND hPageExtract_ = nullptr;

    // 备份页
    HWND hGroup_ = nullptr;
    HWND hBtnAdd_ = nullptr;
    HWND hBtnRemove_ = nullptr;
    HWND hBtnAll_ = nullptr;
    HWND hBtnNone_ = nullptr;
    HWND hList_ = nullptr;
    HWND hLblOutput_ = nullptr;
    HWND hEditOutput_ = nullptr;
    HWND hBtnBrowse_ = nullptr;
    HWND hLblCompress_ = nullptr;
    HWND hCombo_ = nullptr;
    HWND hChkVerify_ = nullptr;
    HWND hBtnStart_ = nullptr;
    HWND hBtnCancel_ = nullptr;

    // 解包页
    HWND hExGroup_ = nullptr;
    HWND hExBtnAdd_ = nullptr;
    HWND hExBtnRemove_ = nullptr;
    HWND hExBtnAll_ = nullptr;
    HWND hExBtnNone_ = nullptr;
    HWND hExList_ = nullptr;
    HWND hExLblOutput_ = nullptr;
    HWND hExEditOutput_ = nullptr;
    HWND hExBtnBrowse_ = nullptr;
    HWND hExChkVerify_ = nullptr;
    HWND hExBtnStart_ = nullptr;
    HWND hExBtnCancel_ = nullptr;

    // 共享底部
    HWND hProgress_ = nullptr;
    HWND hStatus_ = nullptr;
    HWND hLog_ = nullptr;

    HFONT fontUi_ = nullptr;
    HFONT fontBold_ = nullptr;

    std::wstring lastDir_;
    std::wstring lastOutDir_;
    std::wstring lastArchiveDir_;
    std::wstring lastExtractDir_;
    std::thread worker_;
    CancelToken cancel_;
    std::atomic<bool> running_{false};
    bool cancelRequested_ = false;
    int logLines_ = 0;
};

}  // namespace tb
