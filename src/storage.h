// Copyright (c) 2026 Greg
#pragma once

#include <string>
#include <vector>

// Описание одного виджета для панели упорядочивания; поля совпадают с JSON, который получает web/editor.js.
struct WidgetInfo {
    std::wstring id;   // имя папки в %APPDATA%\Overwinlay\widgets
    std::wstring name; // название из widget.json или имя папки
    int width = 360;   // начальный размер на листе, если widget.json не задал свой
    int height = 220;
};

std::wstring AppDataDir();  // %APPDATA%\Overwinlay
std::wstring WidgetsDir();  // %APPDATA%\Overwinlay\widgets
std::wstring LayoutPath();  // %APPDATA%\Overwinlay\layout.json
std::wstring SettingsPath();  // %APPDATA%\Overwinlay\settings.json

// Хранится в settings.json. Модификаторы используют биты MOD_* из RegisterHotKey.
struct AppSettings {
    int hotkeyMods = 0x0003; // MOD_CONTROL | MOD_ALT
    int hotkeyKey = 'O';
    int blur = 42;           // px, 0..80
};

// Формат settings.json читается и пишется вручную; при смене полей нужно поправить обе стороны и web/settings.js.
AppSettings ReadSettings();
bool WriteSettings(const AppSettings& settings);

// Запись в HKCU\...\Run, сверяется с живым реестром, чтобы не устаревать.
bool IsAutostartEnabled();
bool SetAutostartEnabled(bool enabled);

// Создаёт папку виджетов при первом запуске и кладёт туда встроенные часы.
// Повторный вызов существующую папку не трогает, чтобы не затереть пользовательские виджеты.
void SeedDefaultWidgets();
// Возвращает только подпапки с index.html, отсортированные по названию без учёта регистра.
std::vector<WidgetInfo> ScanWidgets();
// layout.json не разбирается в C++: страница сама проверяет JSON и нормализует координаты.
std::string ReadLayout();
bool WriteLayout(const std::string& json);
// Открывает папку виджетов в проводнике; ошибку запуска не показываем, окно и так служит ответом.
void OpenWidgetsFolder();
