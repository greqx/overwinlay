// Copyright (c) 2026 Greg
#pragma once

#include <windows.h>
#include <string>

#include "com_ptr.h"
#include "storage.h"

struct ICoreWebView2;
struct ICoreWebView2Controller;
struct ICoreWebView2Environment;
struct BlurFrame;

// Fullscreen topmost sheet (WebView2 + blurred screenshot of the desktop).
// Created hidden; Show() captures the monitor under the cursor and presents it.
class Overlay {
public:
    Overlay();
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    bool Create(HINSTANCE instance, HWND notifyWindow, std::wstring webRoot);
    void Shutdown();

    void Toggle();
    void Show();
    void Hide();
    bool IsVisible() const { return visible_; }
    void OnHotkey(int id);
    std::wstring HotkeyLabel() const { return hotkeyLabel_; }

    // Called back by WebView2 handlers.
    void OnEnvironmentReady(HRESULT hr, ICoreWebView2Environment* env);
    void OnControllerReady(HRESULT hr, ICoreWebView2Controller* controller);
    void OnWebMessage(const std::wstring& message);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

    bool StartWebView();
    void ConfigureWebView();
    void NavigateToPage();
    void SendFrame(const BlurFrame& frame);
    void SendLayout();
    void SendWidgets();
    void SendSettings();
    void FinishHide();

    void RegisterInitialHotkey();
    bool ApplyToggleHotkey(UINT mods, UINT key);
    void RegisterVisibleHotkeys();
    void UnregisterVisibleHotkeys();
    void StartHotkeyRecording();
    void CancelHotkeyRecording();
    void SetWidgetTab(bool on);
    void SetBlur(int blur);
    void SetAutostart(bool enabled);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND notify_ = nullptr;
    std::wstring webRoot_;
    std::wstring userDataDir_;

    AppSettings settings_;
    std::wstring hotkeyLabel_;
    bool toggleRegistered_ = false;
    bool recording_ = false;
    bool widgetTab_ = false; // a widget control owns Tab while it has keyboard focus

    bool visible_ = false;
    bool hiding_ = false; // fade-out in progress, the page will say when it is done
    bool pageReady_ = false;
    bool pendingShow_ = false;
    bool shuttingDown_ = false;

    ComPtr<ICoreWebView2Environment> environment_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> webview_;
};
