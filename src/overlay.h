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

// Полноэкранный лист поверх всех окон (WebView2 и размытый снимок рабочего стола).
// Создаётся скрытым; Show() снимает монитор под курсором и показывает лист.
class Overlay {
public:
    Overlay();
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    // Создаёт скрытое окно, регистрирует первое сочетание и запускает WebView2; false означает, что работать нечем.
    bool Create(HINSTANCE instance, HWND notifyWindow, std::wstring webRoot);
    // Идемпотентен: вызывается и из деструктора, и из main после выхода из цикла сообщений.
    void Shutdown();

    void Toggle();
    void Show();
    void Hide();
    bool IsVisible() const { return visible_; }
    void OnHotkey(int id);
    // Подпись текущего сочетания для трея и настроек; пустая, если ни одно сочетание зарегистрировать не удалось.
    std::wstring HotkeyLabel() const { return hotkeyLabel_; }

    // Вызывается из обработчиков WebView2.
    void OnEnvironmentReady(HRESULT hr, ICoreWebView2Environment* env);
    void OnControllerReady(HRESULT hr, ICoreWebView2Controller* controller);
    void OnWebMessage(const std::wstring& message);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

    bool StartWebView();
    void ConfigureWebView();
    void NavigateToPage();
    // Отправляет странице размытый снимок экрана; пустой кадр игнорируется.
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
    HWND notify_ = nullptr; // окно трея, которому приходят WM_HOTKEY и kMsgTrayRefresh
    std::wstring webRoot_;
    std::wstring userDataDir_;

    AppSettings settings_;
    std::wstring hotkeyLabel_;
    bool toggleRegistered_ = false; // глобальное сочетание показа и скрытия сейчас зарегистрировано
    bool recording_ = false;        // идёт запись нового сочетания, глобальные клавиши на это время сняты
    bool widgetTab_ = false;        // элемент виджета забирает Tab, пока у него фокус

    bool visible_ = false; // окно показано, в том числе пока длится затухание
    bool hiding_ = false;  // идёт затухание, страница сообщит, когда закончит
    bool pageReady_ = false;   // страница прислала ready и готова принимать данные
    bool pendingShow_ = false; // Show() вызвали до готовности страницы, покажем сразу после ready
    bool shuttingDown_ = false; // защита от колбэков WebView2, пришедших после начала остановки

    // Держим все три объекта: окружение создаёт контроллер, контроллер управляет размером и фокусом, webview принимает сообщения.
    ComPtr<ICoreWebView2Environment> environment_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> webview_;
};
