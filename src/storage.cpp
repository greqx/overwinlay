// Copyright (c) 2026 Greg
#include "storage.h"

#include "util.h"

#include <shellapi.h>
#include <cwchar>
#include <cwctype>

namespace {

// Границы совпадают с редактором на странице: слишком маленький виджет неудобно тащить, слишком большой не поместится на экран.
constexpr int kDefaultWidth = 360;
constexpr int kDefaultHeight = 220;
constexpr int kMinSide = 80;
constexpr int kMaxSide = 4000;

bool DirectoryExists(const std::wstring& path)
{
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool FileExists(const std::wstring& path)
{
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::string ReadFileBytes(const std::wstring& path)
{
    std::string data;
    // FILE_SHARE_WRITE позволяет читать файл, пока редактор или другой процесс ещё держит его открытым на запись.
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return data;

    // 16 МБ с запасом хватает widget.json и layout.json; файл большего размера считаем мусором и не читаем в память.
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < 16 * 1024 * 1024) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr))
            data.resize(read);
        else
            data.clear();
    }
    CloseHandle(file);

    // Убираем BOM UTF-8: Блокнот любит его добавлять.
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF)
        data.erase(0, 3);
    return data;
}

void CopyDirectory(const std::wstring& from, const std::wstring& to)
{
    CreateDirectoryW(to.c_str(), nullptr);

    WIN32_FIND_DATAW entry{};
    HANDLE find = FindFirstFileW((from + L"\\*").c_str(), &entry);
    if (find == INVALID_HANDLE_VALUE)
        return;

    // FindFirstFileW отдаёт "." и "..": без пропуска рекурсия ушла бы в бесконечный цикл.
    do {
        if (wcscmp(entry.cFileName, L".") == 0 || wcscmp(entry.cFileName, L"..") == 0)
            continue;
        const std::wstring source = from + L"\\" + entry.cFileName;
        const std::wstring target = to + L"\\" + entry.cFileName;
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            CopyDirectory(source, target);
        else
            // FALSE разрешает перезапись: при первом заполнении папки старых файлов там ещё нет.
            CopyFileW(source.c_str(), target.c_str(), FALSE);
    } while (FindNextFileW(find, &entry));
    FindClose(find);
}

// widget.json маленький и написан вручную, поэтому хватает пары поисков.
std::wstring ExtractJsonString(const std::wstring& text, const wchar_t* key)
{
    const std::wstring quoted = std::wstring(L"\"") + key + L"\"";
    size_t pos = text.find(quoted);
    if (pos == std::wstring::npos)
        return {};
    pos = text.find(L':', pos + quoted.size());
    if (pos == std::wstring::npos)
        return {};
    ++pos;
    while (pos < text.size() && iswspace(text[pos]))
        ++pos;
    if (pos >= text.size() || text[pos] != L'"')
        return {};

    ++pos;
    std::wstring out;
    while (pos < text.size() && text[pos] != L'"') {
        // Разбираем только простые escape-последовательности; \uXXXX в widget.json не используется и останется как есть.
        if (text[pos] == L'\\' && pos + 1 < text.size()) {
            ++pos;
            const wchar_t escaped = text[pos];
            if (escaped == L'n')
                out += L'\n';
            else if (escaped == L't')
                out += L'\t';
            else
                out += escaped;
        } else {
            out += text[pos];
        }
        ++pos;
    }
    return out;
}

int ExtractJsonInt(const std::wstring& text, const wchar_t* key, int fallback)
{
    const std::wstring quoted = std::wstring(L"\"") + key + L"\"";
    size_t pos = text.find(quoted);
    if (pos == std::wstring::npos)
        return fallback;
    pos = text.find(L':', pos + quoted.size());
    if (pos == std::wstring::npos)
        return fallback;
    ++pos;
    while (pos < text.size() && iswspace(text[pos]))
        ++pos;

    // wcstol сам пропускает пробелы и знак, но не проверяет хвост после числа: для ручного widget.json этого достаточно.
    const wchar_t* start = text.c_str() + pos;
    wchar_t* end = nullptr;
    const long value = wcstol(start, &end, 10);
    if (end == start)
        return fallback;
    return static_cast<int>(value);
}

// Ноль и отрицательные значения означают, что размер не задан, поэтому берём значение по умолчанию, а не минимум.
int ClampSide(int value, int fallback)
{
    if (value <= 0)
        return fallback;
    if (value < kMinSide)
        return kMinSide;
    if (value > kMaxSide)
        return kMaxSide;
    return value;
}

constexpr int kMinBlur = 0;
constexpr int kMaxBlur = 80;
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"Overwinlay";

// GetModuleFileNameW при нехватке буфера возвращает его размер, поэтому удваиваем строку, пока путь не поместится целиком.
std::wstring ExecutablePath()
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0)
            return {};
        if (length < path.size()) {
            path.resize(length);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

// Пишем во временный файл и атомарно заменяем им основной: при сбое записи старые layout.json или settings.json останутся целыми.
bool WriteJsonFile(const std::wstring& path, const std::string& json)
{
    const std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    DWORD written = 0;
    const BOOL ok = WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
    CloseHandle(file);
    if (!ok || written != json.size())
        return false;

    // WRITE_THROUGH не даёт Windows сообщить об успехе раньше, чем данные действительно сброшены на диск.
    return MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

} // namespace

std::wstring AppDataDir()
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", buffer, MAX_PATH);
    // У обычного пользователя APPDATA есть всегда; запасной путь рядом с exe нужен только для нестандартного окружения.
    const std::wstring base = (length > 0 && length < MAX_PATH) ? std::wstring(buffer, length) : ModuleDir();
    const std::wstring dir = base + L"\\Overwinlay";
    // Ошибку уже существующей папки намеренно игнорируем, остальные проблемы проявятся при записи файлов.
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring WidgetsDir()
{
    const std::wstring dir = AppDataDir() + L"\\widgets";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring LayoutPath()
{
    return AppDataDir() + L"\\layout.json";
}

void SeedDefaultWidgets()
{
    const std::wstring target = AppDataDir() + L"\\widgets";
    // Проверяем саму папку, а не наличие часов: если пользователь однажды удалил все виджеты, стартовый пример не вернётся.
    if (DirectoryExists(target))
        return;

    CreateDirectoryW(target.c_str(), nullptr);
    const std::wstring sample = ModuleDir() + L"\\samples\\widgets\\clock";
    if (DirectoryExists(sample))
        CopyDirectory(sample, target + L"\\clock");
}

std::vector<WidgetInfo> ScanWidgets()
{
    std::vector<WidgetInfo> widgets;
    const std::wstring root = WidgetsDir();

    WIN32_FIND_DATAW entry{};
    HANDLE find = FindFirstFileW((root + L"\\*").c_str(), &entry);
    if (find == INVALID_HANDLE_VALUE)
        return widgets;

    // Виджетом считается только подпапка с index.html: файлы в корне и пустые папки пропускаем.
    do {
        if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        if (wcscmp(entry.cFileName, L".") == 0 || wcscmp(entry.cFileName, L"..") == 0)
            continue;

        const std::wstring dir = root + L"\\" + entry.cFileName;
        if (!FileExists(dir + L"\\index.html"))
            continue;

        WidgetInfo info;
        info.id = entry.cFileName;
        // Имя папки служит запасным названием, если widget.json нет или поле name в нём пустое.
        info.name = info.id;
        info.width = kDefaultWidth;
        info.height = kDefaultHeight;

        const std::string metaBytes = ReadFileBytes(dir + L"\\widget.json");
        if (!metaBytes.empty()) {
            const std::wstring meta = Utf8ToWide(metaBytes);
            const std::wstring name = ExtractJsonString(meta, L"name");
            if (!name.empty())
                info.name = name;
            info.width = ClampSide(ExtractJsonInt(meta, L"width", kDefaultWidth), kDefaultWidth);
            info.height = ClampSide(ExtractJsonInt(meta, L"height", kDefaultHeight), kDefaultHeight);
        }
        widgets.push_back(std::move(info));
    } while (FindNextFileW(find, &entry));
    FindClose(find);

    // Порядок файловой системы произволен, поэтому сортируем список, чтобы он не прыгал между сканированиями.
    for (size_t i = 1; i < widgets.size(); ++i) {
        WidgetInfo current = std::move(widgets[i]);
        size_t j = i;
        while (j > 0 && _wcsicmp(widgets[j - 1].name.c_str(), current.name.c_str()) > 0) {
            widgets[j] = std::move(widgets[j - 1]);
            --j;
        }
        widgets[j] = std::move(current);
    }
    return widgets;
}

std::string ReadLayout()
{
    return ReadFileBytes(LayoutPath());
}

bool WriteLayout(const std::string& json)
{
    return WriteJsonFile(LayoutPath(), json);
}

std::wstring SettingsPath()
{
    return AppDataDir() + L"\\settings.json";
}

AppSettings ReadSettings()
{
    AppSettings settings;
    const std::string bytes = ReadFileBytes(SettingsPath());
    if (bytes.empty())
        return settings;

    const std::wstring text = Utf8ToWide(bytes);
    // Отсутствующее или битое поле получает -1 и не меняет значение по умолчанию: файл могли испортить вручную.
    const int mods = ExtractJsonInt(text, L"mods", -1);
    const int key = ExtractJsonInt(text, L"key", -1);
    const int blur = ExtractJsonInt(text, L"blur", -1);

    // RegisterHotKey принимает только байтовый диапазон виртуальных клавиш, поэтому 0 и значения больше 0xFF отбрасываем.
    if (key > 0 && key < 0x100)
        settings.hotkeyKey = key;
    // Значимы только четыре бита модификаторов; требуем Ctrl, Alt или Win,
    // чтобы сохранённое сочетание не было голой клавишей или одним Shift.
    if (mods >= 0 && (mods & ~0x0F) == 0 && (mods & 0x0B) != 0)
        settings.hotkeyMods = mods;
    if (blur >= 0)
        settings.blur = blur < kMinBlur ? kMinBlur : (blur > kMaxBlur ? kMaxBlur : blur);
    return settings;
}

// JSON собираем вручную, чтобы не тащить библиотеку в exe; формат должен совпадать с разбором в ReadSettings() выше.
bool WriteSettings(const AppSettings& settings)
{
    std::string json = "{\"version\":1,\"hotkey\":{\"mods\":";
    json += std::to_string(settings.hotkeyMods);
    json += ",\"key\":";
    json += std::to_string(settings.hotkeyKey);
    json += "},\"blur\":";
    json += std::to_string(settings.blur);
    json += "}\n";
    return WriteJsonFile(SettingsPath(), json);
}

// Смотрим живой реестр, а не settings.json: пользователь мог отключить автозапуск в диспетчере задач или установщике.
bool IsAutostartEnabled()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    const LONG result = RegQueryValueExW(key, kRunValue, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

bool SetAutostartEnabled(bool enabled)
{
    if (!enabled) {
        HKEY key = nullptr;
        // Если ключа Run или самого значения уже нет, выключение считается успешным: желаемого состояния мы достигли.
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
            return true;
        const LONG result = RegDeleteValueW(key, kRunValue);
        RegCloseKey(key);
        return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
    }

    const std::wstring exe = ExecutablePath();
    if (exe.empty())
        return false;
    // Путь в кавычках: в Program Files и в профилях пользователей встречаются пробелы.
    const std::wstring command = L"\"" + exe + L"\"";
    const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        return false;
    const LONG result = RegSetValueExW(key, kRunValue, 0, REG_SZ,
                                       reinterpret_cast<const BYTE*>(command.c_str()), bytes);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

void OpenWidgetsFolder()
{
    const std::wstring dir = WidgetsDir();
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
