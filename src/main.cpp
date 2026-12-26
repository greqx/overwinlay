// Copyright (c) 2026 Greg
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <string>

#include "app.h"
#include "overlay.h"
#include "resource.h"
#include "storage.h"
#include "util.h"

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayRefresh = kMsgTrayRefresh;
constexpr UINT kTrayIconId = 1;
constexpr UINT kMenuToggle = 1;
constexpr UINT kMenuExit = 2;

HINSTANCE g_instance = nullptr;
HWND g_window = nullptr;
Overlay* g_overlay = nullptr;
NOTIFYICONDATAW g_tray{};
bool g_trayVisible = false;
UINT g_taskbarCreated = 0;

std::wstring TrayTip()
{
    std::wstring tip = L"Overwinlay";
    const std::wstring label = g_overlay ? g_overlay->HotkeyLabel() : std::wstring();
    if (!label.empty()) {
        tip += L" — ";
        tip += label;
    } else {
        tip += L" — hotkey is taken, open from the tray";
    }
    return tip;
}

void UpdateTrayTip()
{
    if (!g_trayVisible)
        return;
    const std::wstring tip = TrayTip();
    lstrcpynW(g_tray.szTip, tip.c_str(), ARRAYSIZE(g_tray.szTip));
    Shell_NotifyIconW(NIM_MODIFY, &g_tray);
}

void AddTrayIcon()
{
    g_tray = {};
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_window;
    g_tray.uID = kTrayIconId;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = kTrayMessage;

    const int small = GetSystemMetrics(SM_CXSMICON);
    g_tray.hIcon = static_cast<HICON>(LoadImageW(g_instance, MAKEINTRESOURCEW(IDI_APP),
                                                 IMAGE_ICON, small, small, LR_DEFAULTCOLOR));
    if (!g_tray.hIcon)
        g_tray.hIcon = LoadIconW(g_instance, MAKEINTRESOURCEW(IDI_APP));

    const std::wstring tip = TrayTip();
    lstrcpynW(g_tray.szTip, tip.c_str(), ARRAYSIZE(g_tray.szTip));

    g_trayVisible = Shell_NotifyIconW(NIM_ADD, &g_tray) != FALSE;
}

void RemoveTrayIcon()
{
    if (g_trayVisible) {
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        g_trayVisible = false;
    }
}

void ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;

    std::wstring toggle = (g_overlay && g_overlay->IsVisible()) ? L"Hide" : L"Show";
    const std::wstring label = g_overlay ? g_overlay->HotkeyLabel() : std::wstring();
    if (!label.empty()) {
        toggle += L"\t";
        toggle += label;
    }
    AppendMenuW(menu, MF_STRING, kMenuToggle, toggle.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(g_window);
    const UINT command = static_cast<UINT>(TrackPopupMenu(
        menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, cursor.x, cursor.y, 0, g_window, nullptr));
    PostMessageW(g_window, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (command == kMenuToggle && g_overlay)
        g_overlay->Toggle();
    else if (command == kMenuExit)
        DestroyWindow(g_window);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == g_taskbarCreated && g_taskbarCreated != 0) {
        AddTrayIcon();
        return 0;
    }
    switch (msg) {
    case kTrayRefresh:
        UpdateTrayTip();
        return 0;
    case kTrayMessage:
        if (LOWORD(lp) == WM_LBUTTONUP && g_overlay) {
            g_overlay->Toggle();
        } else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;
    case WM_HOTKEY:
        if (g_overlay)
            g_overlay->OnHotkey(static_cast<int>(wp));
        return 0;
    case WM_DESTROY:
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Overwinlay.SingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        if (mutex)
            CloseHandle(mutex);
        return 1;
    }

    g_instance = instance;
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    wc.lpszClassName = L"OverwinlayMain";
    RegisterClassExW(&wc);

    g_window = CreateWindowExW(0, L"OverwinlayMain", L"Overwinlay", WS_OVERLAPPED,
                               0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!g_window) {
        if (mutex) {
            ReleaseMutex(mutex);
            CloseHandle(mutex);
        }
        CoUninitialize();
        return 1;
    }

    SeedDefaultWidgets();

    Overlay overlay;
    g_overlay = &overlay;
    if (overlay.Create(instance, g_window, ModuleDir() + L"\\web")) {
        AddTrayIcon();
    } else {
        DestroyWindow(g_window);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_overlay = nullptr;
    overlay.Shutdown();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    CoUninitialize();
    return 0;
}
