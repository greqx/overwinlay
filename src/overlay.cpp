// Copyright (c) 2026 Greg
#include "overlay.h"

#include "app.h"
#include "capture.h"
#include "resource.h"
#include "storage.h"
#include "util.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <WebView2.h>

#include <cstdio>
#include <cwchar>
#include <string>

namespace {

// Виртуальные хосты дают странице и виджетам стабильные https-источники без сети:
// на них держатся postMessage, localStorage и проверки origin в web/bridge.js.
constexpr wchar_t kWindowClass[] = L"OverwinlayOverlay";
constexpr wchar_t kVirtualHost[] = L"overwinlay.local";
constexpr wchar_t kWidgetsHost[] = L"widgets.overwinlay.local";
constexpr wchar_t kIndexUrl[] = L"https://overwinlay.local/index.html";
constexpr wchar_t kLocalPrefix[] = L"https://overwinlay.local/";
constexpr wchar_t kWidgetsPrefix[] = L"https://widgets.overwinlay.local/";
// Страховочный таймер на случай, если страница не пришлёт hidden после затухания.
constexpr UINT_PTR kHideTimerId = 1;
// Чуть дольше затухания в CSS, чтобы страница обычно успевала ответить первой.
constexpr UINT kHideTimeoutMs = 340;

// Минимальная реализация IUnknown для одношаговых колбэков WebView2.
template <class Interface>
class ComCallback : public Interface {
public:
    explicit ComCallback(const IID& iid) : iid_(iid) {}

    // Отдаём только IUnknown и интерфейс конкретного колбэка: других интерфейсов у этой обёртки нет.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, iid_)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG refs = --refs_;
        if (refs == 0)
            delete this;
        return refs;
    }

private:
    IID iid_;
    // Счётчик стартует с нашей ссылки: WebView2 добавляет свою при регистрации, а Release сразу после неё освобождает нашу.
    ULONG refs_ = 1;
};

class EnvironmentCompleted final
    : public ComCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
public:
    explicit EnvironmentCompleted(Overlay* owner)
        : ComCallback(IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler), owner_(owner)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override
    {
        owner_->OnEnvironmentReady(hr, env);
        return S_OK;
    }

private:
    Overlay* owner_;
};

class ControllerCompleted final
    : public ComCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
public:
    explicit ControllerCompleted(Overlay* owner)
        : ComCallback(IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler), owner_(owner)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* controller) override
    {
        owner_->OnControllerReady(hr, controller);
        return S_OK;
    }

private:
    Overlay* owner_;
};

class WebMessageReceived final : public ComCallback<ICoreWebView2WebMessageReceivedEventHandler> {
public:
    explicit WebMessageReceived(Overlay* owner)
        : ComCallback(IID_ICoreWebView2WebMessageReceivedEventHandler), owner_(owner)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,
                                     ICoreWebView2WebMessageReceivedEventArgs* args) override
    {
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw) {
            owner_->OnWebMessage(raw);
            CoTaskMemFree(raw);
        }
        return S_OK;
    }

private:
    Overlay* owner_;
};

// Всплывающие окна и window.open не поддерживаются: любой такой запрос помечаем обработанным и ничего не открываем.
class NewWindowRequested final : public ComCallback<ICoreWebView2NewWindowRequestedEventHandler> {
public:
    explicit NewWindowRequested(Overlay*)
        : ComCallback(IID_ICoreWebView2NewWindowRequestedEventHandler)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,
                                     ICoreWebView2NewWindowRequestedEventArgs* args) override
    {
        args->put_Handled(TRUE);
        return S_OK;
    }
};

// Загружаться может только локальная страница, даже если на окно бросили файл.
class NavigationStarting final : public ComCallback<ICoreWebView2NavigationStartingEventHandler> {
public:
    explicit NavigationStarting(Overlay*)
        : ComCallback(IID_ICoreWebView2NavigationStartingEventHandler)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,
                                     ICoreWebView2NavigationStartingEventArgs* args) override
    {
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
            // Префикс сравниваем вместе с завершающим слэшем, чтобы похожий сторонний хост не прошёл проверку.
            const bool local = wcsncmp(uri, kLocalPrefix, wcslen(kLocalPrefix)) == 0;
            // file:/// остаётся только для старой среды выполнения без виртуальных хостов.
            const bool fileFallback = wcsncmp(uri, L"file:///", 8) == 0;
            if (!local && !fileFallback)
                args->put_Cancel(TRUE);
            CoTaskMemFree(uri);
        }
        return S_OK;
    }
};

// iframe виджетов могут переходить только внутри своего виртуального хоста;
// внешние ссылки открываются через Overwinlay.openExternal(), а не вместо виджета.
class FrameNavigationStarting final : public ComCallback<ICoreWebView2NavigationStartingEventHandler> {
public:
    explicit FrameNavigationStarting(Overlay*)
        : ComCallback(IID_ICoreWebView2NavigationStartingEventHandler)
    {
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,
                                     ICoreWebView2NavigationStartingEventArgs* args) override
    {
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
            const bool widgetHost = wcsncmp(uri, kWidgetsPrefix, wcslen(kWidgetsPrefix)) == 0;
            // about:blank разрешён: его используют пустые iframe и некоторые загрузчики ресурсов.
            const bool blank = wcscmp(uri, L"about:blank") == 0;
            if (!widgetHost && !blank)
                args->put_Cancel(TRUE);
            CoTaskMemFree(uri);
        }
        return S_OK;
    }
};

// Проверки совпадают с isExternalHttpUrl в web/bridge.js: только http/https, длина до 2048 и никаких управляющих символов.
bool IsExternalHttpUrl(const std::wstring& url)
{
    if (url.size() < 8 || url.size() > 2048)
        return false;
    // Первые восемь символов достаточно, чтобы отличить http:// от https:// и привести схему к нижнему регистру.
    std::wstring scheme = url.substr(0, 8);
    for (wchar_t& ch : scheme) {
        if (ch >= L'A' && ch <= L'Z')
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (scheme.rfind(L"http://", 0) != 0 && scheme.rfind(L"https://", 0) != 0)
        return false;
    // Управляющие символы отсекаем, чтобы через строку нельзя было передать лишние параметры оболочке.
    for (const wchar_t ch : url) {
        if (ch < 0x20)
            return false;
    }
    return true;
}

// Экранирование по правилам JSON для UTF-8: имена виджетов и подписи сочетаний могут содержать кавычки и переводы строк.
std::string JsonQuote(const std::wstring& text)
{
    const std::string utf8 = WideToUtf8(text);
    std::string out;
    out.reserve(utf8.size() + 2);
    out += '"';
    for (const char raw : utf8) {
        const auto ch = static_cast<unsigned char>(raw);
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (ch < 0x20) {
                char escaped[8] = {};
                std::snprintf(escaped, sizeof(escaped), "\\u%04x", ch);
                out += escaped;
            } else {
                out += raw;
            }
            break;
        }
    }
    out += '"';
    return out;
}

// Профиль WebView2 лежит в LOCALAPPDATA, а не в Program Files: туда пишутся кэш и localStorage,
// и установка в пользовательскую папку не требует прав администратора.
std::wstring UserDataDir()
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    const std::wstring base =
        (length > 0 && length < MAX_PATH) ? std::wstring(buffer, length) : ModuleDir();
    return base + L"\\Overwinlay\\WebView2";
}

// Подпись должна совпадать с именами клавиш в web/settings.js: одну и ту же клавишу C++ показывает в трее, а страница в настройках.
std::wstring KeyName(UINT vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
        return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= VK_F1 && vk <= VK_F24)
        return L"F" + std::to_wstring(vk - VK_F1 + 1);

    switch (vk) {
    case VK_OEM_COMMA: return L",";
    case VK_OEM_PERIOD: return L".";
    case VK_OEM_MINUS: return L"-";
    case VK_OEM_PLUS: return L"=";
    case VK_OEM_1: return L";";
    case VK_OEM_2: return L"/";
    case VK_OEM_3: return L"`";
    case VK_OEM_4: return L"[";
    case VK_OEM_5: return L"\\";
    case VK_OEM_6: return L"]";
    case VK_OEM_7: return L"'";
    case VK_SPACE: return L"Space";
    case VK_TAB: return L"Tab";
    case VK_RETURN: return L"Enter";
    case VK_BACK: return L"Backspace";
    case VK_INSERT: return L"Insert";
    case VK_DELETE: return L"Delete";
    case VK_HOME: return L"Home";
    case VK_END: return L"End";
    case VK_PRIOR: return L"PageUp";
    case VK_NEXT: return L"PageDown";
    case VK_UP: return L"Up";
    case VK_DOWN: return L"Down";
    case VK_LEFT: return L"Left";
    case VK_RIGHT: return L"Right";
    default: break;
    }
    // Неизвестную клавишу показываем виртуальным кодом, чтобы в настройках не было пустой подписи.
    wchar_t buffer[16] = {};
    std::swprintf(buffer, 16, L"0x%02X", vk);
    return buffer;
}

// Порядок модификаторов фиксирован и не зависит от того, в каком порядке их нажали.
std::wstring FormatHotkeyLabel(UINT mods, UINT vk)
{
    std::wstring label;
    if (mods & MOD_CONTROL) label += L"Ctrl+";
    if (mods & MOD_ALT) label += L"Alt+";
    if (mods & MOD_SHIFT) label += L"Shift+";
    if (mods & MOD_WIN) label += L"Win+";
    label += KeyName(vk);
    return label;
}

bool ValidHotkey(UINT mods, UINT vk)
{
    if ((mods & ~static_cast<UINT>(MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN)) != 0)
        return false;
    // Требуем Ctrl, Alt или Win: голая клавиша или один Shift перехватывали бы обычный ввод во всех окнах.
    // Та же маска 0x0B проверяется в web/settings.js и storage.cpp.
    if ((mods & (MOD_ALT | MOD_CONTROL | MOD_WIN)) == 0)
        return false;
    if (vk == 0 || vk >= 0x100)
        return false;
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN:
    // Esc уже закрывает оверлей и панели, назначать его на показ нельзя.
    case VK_ESCAPE:
        return false;
    default:
        return true;
    }
}

void ReportError(PCWSTR text)
{
    MessageBoxW(nullptr, text, L"Overwinlay", MB_ICONERROR | MB_OK);
}

} // namespace

Overlay::Overlay() = default;

Overlay::~Overlay()
{
    Shutdown();
}

bool Overlay::Create(HINSTANCE instance, HWND notifyWindow, std::wstring webRoot)
{
    instance_ = instance;
    notify_ = notifyWindow;
    webRoot_ = std::move(webRoot);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    wc.hbrBackground = CreateSolidBrush(RGB(11, 13, 20));
    wc.lpszClassName = kWindowClass;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;

    // WS_EX_TOOLWINDOW убирает окно из панели задач и Alt+Tab, WS_POPUP не даёт рамку и заголовок.
    // Фон класса совпадает с фоном страницы, чтобы при изменении размера не мелькал белый цвет.
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kWindowClass, L"Overwinlay",
                            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
    if (!hwnd_)
        return false;

    RegisterInitialHotkey();
    return StartWebView();
}

void Overlay::RegisterInitialHotkey()
{
    settings_ = ReadSettings();
    // MOD_NOREPEAT отсекает автоповтор: удержание сочетания не должно дёргать оверлей туда-сюда.
    const auto tryRegister = [this](UINT mods, UINT key) {
        return RegisterHotKey(notify_, kHotkeyToggle, mods | MOD_NOREPEAT, key) != FALSE;
    };

    if (tryRegister(static_cast<UINT>(settings_.hotkeyMods), static_cast<UINT>(settings_.hotkeyKey))) {
        toggleRegistered_ = true;
        hotkeyLabel_ = FormatHotkeyLabel(static_cast<UINT>(settings_.hotkeyMods),
                                   static_cast<UINT>(settings_.hotkeyKey));
        return;
    }

    // Сохранённое сочетание занято другим приложением, переходим к значениям по умолчанию.
    // Выбранный запасной вариант не сохраняем: при следующем запуске снова попробуем пользовательский, вдруг он освободился.
    struct Choice {
        UINT mods;
        UINT key;
    };
    constexpr Choice kDefaults[] = {
        {MOD_CONTROL | MOD_ALT, 'O'},
        {MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'O'},
        {MOD_CONTROL | MOD_ALT, VK_F11},
    };
    for (const Choice& choice : kDefaults) {
        if (tryRegister(choice.mods, choice.key)) {
            toggleRegistered_ = true;
            hotkeyLabel_ = FormatHotkeyLabel(choice.mods, choice.key);
            return;
        }
    }

    MessageBoxW(nullptr,
                L"Не удалось зарегистрировать глобальное сочетание клавиш: все запасные варианты заняты.\n"
                L"Оверлей по-прежнему можно открыть из значка в трее.",
                L"Overwinlay", MB_ICONWARNING | MB_OK);
}

bool Overlay::ApplyToggleHotkey(UINT mods, UINT key)
{
    const UINT oldMods = static_cast<UINT>(settings_.hotkeyMods);
    const UINT oldKey = static_cast<UINT>(settings_.hotkeyKey);

    if (toggleRegistered_) {
        UnregisterHotKey(notify_, kHotkeyToggle);
        toggleRegistered_ = false;
    }
    if (!RegisterHotKey(notify_, kHotkeyToggle, mods | MOD_NOREPEAT, key)) {
        // Возвращаем старое сочетание, снимала ли его запись или нет.
        toggleRegistered_ = RegisterHotKey(notify_, kHotkeyToggle, oldMods | MOD_NOREPEAT, oldKey) != FALSE;
        return false;
    }

    // Сочетание попадает в settings.json только после успешной регистрации, иначе после перезапуска оно снова оказалось бы занятым.
    toggleRegistered_ = true;
    settings_.hotkeyMods = static_cast<int>(mods);
    settings_.hotkeyKey = static_cast<int>(key);
    hotkeyLabel_ = FormatHotkeyLabel(mods, key);
    WriteSettings(settings_);
    if (notify_)
        PostMessageW(notify_, kMsgTrayRefresh, 0, 0);
    return true;
}

// Esc, Tab и Ctrl+, регистрируются только на время показа: в скрытом оверлее они не должны перехватывать ввод в других программах.
void Overlay::RegisterVisibleHotkeys()
{
    RegisterHotKey(notify_, kHotkeyEscape, MOD_NOREPEAT, VK_ESCAPE);
    // Пока используется элемент виджета в фокусе, Tab принадлежит ему.
    if (!widgetTab_)
        RegisterHotKey(notify_, kHotkeyTab, MOD_NOREPEAT, VK_TAB);
    RegisterHotKey(notify_, kHotkeySettings, MOD_CONTROL | MOD_NOREPEAT, VK_OEM_COMMA);
}

void Overlay::SetWidgetTab(bool on)
{
    widgetTab_ = on;
    // Пока оверлей скрыт или идёт запись сочетания, глобальный Tab и так снят, трогать его не нужно.
    if (!visible_ || hiding_ || recording_)
        return;
    if (on)
        UnregisterHotKey(notify_, kHotkeyTab);
    else
        RegisterHotKey(notify_, kHotkeyTab, MOD_NOREPEAT, VK_TAB);
}

void Overlay::UnregisterVisibleHotkeys()
{
    UnregisterHotKey(notify_, kHotkeyEscape);
    UnregisterHotKey(notify_, kHotkeyTab);
    UnregisterHotKey(notify_, kHotkeySettings);
}

void Overlay::StartHotkeyRecording()
{
    if (recording_)
        return;
    recording_ = true;
    // Снимаем все сочетания, чтобы страница увидела нажимаемую комбинацию,
    // включая Esc / Tab / Ctrl+, которые иначе перехватились бы здесь.
    // Пока идёт запись, WM_HOTKEY не приходят, поэтому нажатия доходят до страницы обычными keydown.
    if (toggleRegistered_) {
        UnregisterHotKey(notify_, kHotkeyToggle);
        toggleRegistered_ = false;
    }
    UnregisterVisibleHotkeys();
}

void Overlay::CancelHotkeyRecording()
{
    if (!recording_)
        return;
    recording_ = false;
    // Если старое сочетание не зарегистрировано (например, его заняли), пробуем вернуть его ещё раз.
    if (!toggleRegistered_) {
        toggleRegistered_ = RegisterHotKey(notify_, kHotkeyToggle,
                                           static_cast<UINT>(settings_.hotkeyMods) | MOD_NOREPEAT,
                                           static_cast<UINT>(settings_.hotkeyKey)) != FALSE;
    }
    if (visible_ && !hiding_)
        RegisterVisibleHotkeys();
}

void Overlay::SetBlur(int blur)
{
    // Ограничение 0..80 продублировано в settings.js и storage.cpp, чтобы испорченный settings.json не сломал CSS.
    if (blur < 0)
        blur = 0;
    if (blur > 80)
        blur = 80;
    settings_.blur = blur;
    // Страница присылает set-blur только на отпускание ползунка, поэтому запись в диск не идёт на каждое движение.
    WriteSettings(settings_);
}

void Overlay::SetAutostart(bool enabled)
{
    const bool ok = SetAutostartEnabled(enabled);
    // Возвращаем фактическое состояние реестра, а не запрошенное: если запись не удалась, переключатель вернётся в реальное положение.
    const bool actual = IsAutostartEnabled();
    if (webview_) {
        std::wstring json = L"{\"type\":\"autostart\",\"ok\":";
        json += (ok ? L"true" : L"false");
        json += L",\"enabled\":";
        json += (actual ? L"true" : L"false");
        json += L"}";
        webview_->PostWebMessageAsJson(json.c_str());
    }
}

bool Overlay::StartWebView()
{
    // Загрузчик берём строго рядом с exe, чтобы не зависеть от PATH и случайной версии в системе.
    const std::wstring loaderPath = ModuleDir() + L"\\WebView2Loader.dll";
    HMODULE loader = LoadLibraryW(loaderPath.c_str());
    if (!loader) {
        ReportError(L"Не удалось загрузить WebView2Loader.dll.\n"
                    L"Положите её рядом с overwinlay.exe.");
        return false;
    }

    // Функцию ищем по имени: DLL от старой версии SDK может не экспортировать её, и тогда мы покажем понятную ошибку.
    auto createEnvironment =
        reinterpret_cast<decltype(&CreateCoreWebView2EnvironmentWithOptions)>(
            GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!createEnvironment) {
        ReportError(L"Файл WebView2Loader.dll повреждён или слишком старый.");
        return false;
    }

    // Папку профиля создаём заранее: WebView2 не всегда создаёт вложенные каталоги сам.
    userDataDir_ = UserDataDir();
    SHCreateDirectoryExW(nullptr, userDataDir_.c_str(), nullptr);

    auto* handler = new EnvironmentCompleted(this);
    const HRESULT hr = createEnvironment(nullptr, userDataDir_.c_str(), nullptr, handler);
    handler->Release();
    if (FAILED(hr)) {
        ReportError(L"WebView2 не запустился. Проверьте, что установлена среда выполнения WebView2.");
        return false;
    }
    return true;
}

void Overlay::OnEnvironmentReady(HRESULT hr, ICoreWebView2Environment* env)
{
    // Колбэк может прийти уже после Shutdown: молча выходим, чтобы не трогать уничтоженные объекты.
    if (shuttingDown_)
        return;
    if (FAILED(hr) || !env) {
        ReportError(L"Не удалось создать окружение WebView2.\n"
                    L"Проверьте, что установлена среда выполнения WebView2.");
        return;
    }

    environment_ = env;
    auto* handler = new ControllerCompleted(this);
    const HRESULT result = environment_->CreateCoreWebView2Controller(hwnd_, handler);
    handler->Release();
    if (FAILED(result))
        ReportError(L"WebView2 не удалось создать окно просмотра.");
}

void Overlay::OnControllerReady(HRESULT hr, ICoreWebView2Controller* controller)
{
    if (shuttingDown_)
        return;
    if (FAILED(hr) || !controller) {
        ReportError(L"WebView2 не удалось создать окно просмотра.");
        return;
    }

    controller_ = controller;
    controller_->put_IsVisible(TRUE);
    // Контроллер создаётся размером 1x1 из Create(); сразу растягиваем его на клиентскую область, чтобы не ждать WM_SIZE.
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    controller_->put_Bounds(rc);

    // Тёмный фон вместо белого по умолчанию, пока загружается страница.
    ComPtr<ICoreWebView2Controller2> controller2;
    if (SUCCEEDED(controller_->QueryInterface(IID_ICoreWebView2Controller2,
                                              reinterpret_cast<void**>(controller2.Put())))) {
        const COREWEBVIEW2_COLOR background{255, 11, 13, 20};
        controller2->put_DefaultBackgroundColor(background);
    }

    controller_->get_CoreWebView2(webview_.Put());
    ConfigureWebView();
    NavigateToPage();
}

void Overlay::ConfigureWebView()
{
    // Отключаем всё, что превращает оверлей в браузер: контекстное меню, DevTools, статусную строку, масштаб и alert/confirm/prompt.
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(webview_->get_Settings(settings.Put())) && settings) {
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);

        // Settings3 есть только в более новом Runtime: на старом просто пропускаем отключение горячих клавиш браузера.
        ComPtr<ICoreWebView2Settings3> settings3;
        if (SUCCEEDED(settings->QueryInterface(IID_ICoreWebView2Settings3,
                                               reinterpret_cast<void**>(settings3.Put()))))
            settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    }

    // Обработчики создаём в куче: WebView2 хранит COM-ссылку на каждый, а Release после регистрации освобождает только нашу.
    EventRegistrationToken token{};
    auto* messages = new WebMessageReceived(this);
    webview_->add_WebMessageReceived(messages, &token);
    messages->Release();

    auto* popups = new NewWindowRequested(this);
    webview_->add_NewWindowRequested(popups, &token);
    popups->Release();

    auto* navigation = new NavigationStarting(this);
    webview_->add_NavigationStarting(navigation, &token);
    navigation->Release();

    auto* frameNavigation = new FrameNavigationStarting(this);
    webview_->add_FrameNavigationStarting(frameNavigation, &token);
    frameNavigation->Release();
}

void Overlay::NavigateToPage()
{
    // ICoreWebView2_3 умеет отдавать локальные папки как https-хосты: так страница и виджеты получают нормальные origin.
    ComPtr<ICoreWebView2_3> webview3;
    if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_3,
                                           reinterpret_cast<void**>(webview3.Put())))) {
        webview3->SetVirtualHostNameToFolderMapping(
            kVirtualHost, webRoot_.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        webview3->SetVirtualHostNameToFolderMapping(
            kWidgetsHost, WidgetsDir().c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        webview_->Navigate(kIndexUrl);
        return;
    }

    // Старая среда выполнения без виртуальных хостов: грузим страницу прямо с диска.
    // В file URL нужны прямые слэши и закодированные пробелы, иначе Navigate не найдёт файл.
    std::wstring url = L"file:///";
    for (wchar_t ch : webRoot_) {
        if (ch == L'\\')
            url += L'/';
        else if (ch == L' ')
            url += L"%20";
        else
            url += ch;
    }
    url += L"/index.html";
    webview_->Navigate(url.c_str());
}

// Строковый протокол со страницей: команды приходят короткими именами, данные уходят обратно с префиксами layout:, widgets:, settings:.
// Формат намеренно простой, чтобы не тащить JSON-библиотеку в C++; менять имена нужно синхронно с web/app.js.
void Overlay::OnWebMessage(const std::wstring& message)
{
    if (message == L"ready") {
        pageReady_ = true;
        // Сначала отдаём данные: страница не должна успеть показать лист с пустой раскладкой и настройками по умолчанию.
        SendLayout();
        SendWidgets();
        SendSettings();
        // Если сочетание нажали до готовности страницы, показываем сразу после ответа ready.
        if (pendingShow_) {
            pendingShow_ = false;
            Show();
        }
    } else if (message == L"close") {
        Hide();
    } else if (message == L"hidden") {
        // Страница сообщает, что переход прозрачности закончен; таймер в Hide() остаётся страховкой.
        if (hiding_)
            FinishHide();
    } else if (message == L"scan-widgets") {
        SendWidgets();
    } else if (message == L"edit-toggle") {
        // Запасной вариант, если глобальное сочетание с Tab не зарегистрировалось.
        if (webview_ && visible_ && !hiding_)
            webview_->PostWebMessageAsJson(L"{\"type\":\"edit-toggle\"}");
    } else if (message == L"settings-toggle") {
        // Запасной вариант, если глобальное сочетание Ctrl+, не зарегистрировалось.
        if (webview_ && visible_ && !hiding_)
            webview_->PostWebMessageAsJson(L"{\"type\":\"settings-toggle\"}");
    } else if (message == L"open-widgets-folder") {
        OpenWidgetsFolder();
    } else if (message == L"hotkey-record-start") {
        StartHotkeyRecording();
    } else if (message == L"hotkey-record-cancel") {
        CancelHotkeyRecording();
    } else if (message.rfind(L"save-layout:", 0) == 0) {
        // JSON уже проверен и собран страницей; C++ сохраняет строку как есть.
        WriteLayout(WideToUtf8(message.substr(12)));
    } else if (message.rfind(L"open-url:", 0) == 0) {
        const std::wstring url = message.substr(9);
        // Проверяем URL ещё раз на стороне C++: страница могла быть изменена, а ShellExecute выполняет любой протокол.
        if (IsExternalHttpUrl(url)) {
            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            // Оверлей всегда поверх окон, поэтому прячемся, чтобы было видно браузер.
            Hide();
        }
    } else if (message.rfind(L"widget-tab:", 0) == 0) {
        SetWidgetTab(message.c_str()[11] == L'1');
    } else if (message.rfind(L"set-hotkey:", 0) == 0) {
        // Формат сообщения: set-hotkey:<mods>:<vk>
        // Страница уже проверила комбинацию, но C++ проверяет снова: RegisterHotKey принимает не любую клавишу и не любые биты.
        unsigned mods = 0;
        unsigned key = 0;
        if (std::swscanf(message.c_str() + 11, L"%u:%u", &mods, &key) == 2 && ValidHotkey(mods, key)) {
            const bool ok = ApplyToggleHotkey(mods, key);
            CancelHotkeyRecording(); // возвращает Esc / Tab / Ctrl+, и старое сочетание при ошибке
            if (webview_) {
                const std::wstring label =
                    Utf8ToWide(JsonQuote(FormatHotkeyLabel(static_cast<UINT>(settings_.hotkeyMods),
                                                     static_cast<UINT>(settings_.hotkeyKey))));
                std::wstring json = L"{\"type\":\"hotkey\",\"ok\":";
                json += (ok ? L"true" : L"false");
                json += L",\"label\":";
                json += label;
                json += L"}";
                webview_->PostWebMessageAsJson(json.c_str());
            }
        } else if (webview_) {
            CancelHotkeyRecording();
            webview_->PostWebMessageAsJson(
                L"{\"type\":\"hotkey\",\"ok\":false,\"label\":\"\"}");
        }
    } else if (message.rfind(L"set-blur:", 0) == 0) {
        // wcstol на мусоре вернёт 0, а SetBlur всё равно ограничит значение диапазоном.
        SetBlur(static_cast<int>(wcstol(message.c_str() + 9, nullptr, 10)));
    } else if (message.rfind(L"set-autostart:", 0) == 0) {
        SetAutostart(message.c_str()[14] == L'1');
    }
}

void Overlay::SendLayout()
{
    if (!webview_)
        return;
    // Если layout.json ещё нет, уходит пустая строка, и страница начинает с пустого листа.
    const std::wstring message = L"layout:" + Utf8ToWide(ReadLayout());
    webview_->PostWebMessageAsString(message.c_str());
}

void Overlay::SendWidgets()
{
    if (!webview_)
        return;

    // Привязываем заново при каждом сканировании, чтобы всё работало даже после потери папки %APPDATA% или очистки кэша.
    ComPtr<ICoreWebView2_3> webview3;
    if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_3,
                                           reinterpret_cast<void**>(webview3.Put())))) {
        webview3->SetVirtualHostNameToFolderMapping(
            kWidgetsHost, WidgetsDir().c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
    }

    // JSON собираем вручную, чтобы не тянуть библиотеку; JsonQuote экранирует только то, что требует формат.
    std::string json = "[";
    bool first = true;
    for (const WidgetInfo& widget : ScanWidgets()) {
        if (!first)
            json += ',';
        first = false;
        json += "{\"id\":";
        json += JsonQuote(widget.id);
        json += ",\"name\":";
        json += JsonQuote(widget.name);
        json += ",\"width\":";
        json += std::to_string(widget.width);
        json += ",\"height\":";
        json += std::to_string(widget.height);
        json += '}';
    }
    json += ']';

    const std::wstring message = L"widgets:" + Utf8ToWide(json);
    webview_->PostWebMessageAsString(message.c_str());
}

void Overlay::SendSettings()
{
    if (!webview_)
        return;
    // Автозапуск читаем из реестра при каждой отправке, поэтому настройки не расходятся с системой.
    const std::wstring label = Utf8ToWide(JsonQuote(FormatHotkeyLabel(
        static_cast<UINT>(settings_.hotkeyMods), static_cast<UINT>(settings_.hotkeyKey))));

    std::wstring json = L"{\"hotkey\":{\"mods\":";
    json += std::to_wstring(settings_.hotkeyMods);
    json += L",\"key\":";
    json += std::to_wstring(settings_.hotkeyKey);
    json += L",\"label\":";
    json += label;
    json += L"},\"blur\":";
    json += std::to_wstring(settings_.blur);
    json += L",\"autostart\":";
    json += (IsAutostartEnabled() ? L"true" : L"false");
    json += L"}";

    const std::wstring message = L"settings:" + json;
    webview_->PostWebMessageAsString(message.c_str());
}

void Overlay::SendFrame(const BlurFrame& frame)
{
    if (!webview_ || frame.base64.empty())
        return;

    // Кадр уходит готовым объектом через PostWebMessageAsJson, поэтому странице не нужен лишний JSON.parse.
    std::string json;
    json.reserve(frame.base64.size() + 96);
    json += "{\"type\":\"frame\",\"width\":";
    json += std::to_string(frame.width);
    json += ",\"height\":";
    json += std::to_string(frame.height);
    json += ",\"image\":\"data:image/jpeg;base64,";
    json += frame.base64;
    json += "\"}";

    // Данные состоят только из ASCII (base64 и знаки JSON), поэтому посимвольное расширение байтов безопасно.
    const std::wstring wide(json.begin(), json.end());
    webview_->PostWebMessageAsJson(wide.c_str());
}

void Overlay::Show()
{
    if (!hwnd_ || shuttingDown_)
        return;
    if (!pageReady_) {
        // Страница ещё грузится: запоминаем показ, обработчик ready вызовет Show() повторно.
        pendingShow_ = true;
        return;
    }
    if (visible_ && !hiding_)
        return;

    if (hiding_) {
        // Сочетание нажали снова, пока шло затухание: возвращаем оверлей и снимаем страховочный таймер.
        KillTimer(hwnd_, kHideTimerId);
        hiding_ = false;
    }

    // Оверлей занимает весь монитор под курсором: на нескольких экранах он открывается там, где сейчас работает пользователь.
    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
        return;
    const RECT area = info.rcMonitor;

    const BlurFrame frame = CaptureScreenForBlur(area);

    // Кадр отправляем до показа окна, чтобы не мелькал тёмный фон без обоев.
    SetWindowPos(hwnd_, HWND_TOPMOST, area.left, area.top, area.right - area.left,
                 area.bottom - area.top, SWP_SHOWWINDOW);
    SendFrame(frame);
    visible_ = true;
    widgetTab_ = false;
    // Забираем фокус, чтобы Esc и Tab работали сразу, без клика по оверлею.
    SetForegroundWindow(hwnd_);
    RegisterVisibleHotkeys();
    // Фокус внутрь WebView2 нужен, чтобы страница получала клавиатуру, включая Tab внутри виджетов.
    if (controller_)
        controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void Overlay::Hide()
{
    if (!hwnd_ || !visible_ || hiding_)
        return;
    if (!pageReady_ || !webview_) {
        // Страница ещё не готова, анимации нет: прячем окно сразу.
        FinishHide();
        return;
    }

    // Даём странице погасить лист, затем FinishHide() убирает окно.
    hiding_ = true;
    webview_->PostWebMessageAsJson(L"{\"type\":\"hide\"}");
    SetTimer(hwnd_, kHideTimerId, kHideTimeoutMs, nullptr);
}

void Overlay::FinishHide()
{
    if (!hwnd_)
        return;
    // Повторный вызов безопасен: второй hidden или сработавший таймер уже ничего не изменят.
    KillTimer(hwnd_, kHideTimerId);
    hiding_ = false;
    widgetTab_ = false;
    UnregisterVisibleHotkeys();
    if (visible_) {
        ShowWindow(hwnd_, SW_HIDE);
        visible_ = false;
    }
}

void Overlay::Toggle()
{
    if (visible_ && !hiding_)
        Hide();
    else
        Show();
}

void Overlay::OnHotkey(int id)
{
    if (id == kHotkeyToggle) {
        Toggle();
    } else if (id == kHotkeyEscape) {
        Hide();
    } else if ((id == kHotkeyTab || id == kHotkeySettings) && webview_ && visible_ && !hiding_) {
        // Страница сама решает, что делать с сочетанием панели, пока открыта другая.
        webview_->PostWebMessageAsJson(id == kHotkeyTab ? L"{\"type\":\"edit-toggle\"}"
                                                        : L"{\"type\":\"settings-toggle\"}");
    }
}

void Overlay::Shutdown()
{
    if (shuttingDown_)
        return;
    shuttingDown_ = true;

    // Сначала снимаем сочетания и отпускаем WebView2, только потом уничтожаем окно: колбэки не должны прийти в мёртвый объект.
    UnregisterHotKey(notify_, kHotkeyToggle);
    UnregisterVisibleHotkeys();
    webview_.Reset();
    if (controller_) {
        controller_->Close();
        controller_.Reset();
    }
    environment_.Reset();

    if (hwnd_) {
        HWND hwnd = hwnd_;
        hwnd_ = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        DestroyWindow(hwnd);
    }
}

LRESULT CALLBACK Overlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    // Указатель на объект храним в GWLP_USERDATA: обычный WNDPROC не может быть нестатическим методом класса.
    Overlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Overlay*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wp, lp);
    return self->HandleMessage(msg, wp, lp);
}

LRESULT Overlay::HandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        // Растягиваем WebView2 на всю клиентскую область, иначе после показа он останется размером 1x1.
        if (controller_) {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            controller_->put_Bounds(rc);
        }
        return 0;
    case WM_CLOSE:
        // Alt+F4 или закрытие окна извне прячет оверлей, а не завершает программу.
        Hide();
        return 0;
    case WM_TIMER:
        if (wp == kHideTimerId) {
            FinishHide();
            return 0;
        }
        break;
    case WM_KEYDOWN:
        // Esc ловим и на уровне окна: так он работает, даже если фокус не попал внутрь WebView2.
        if (wp == VK_ESCAPE) {
            Hide();
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
