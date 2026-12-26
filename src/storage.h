// Copyright (c) 2026 Greg
#pragma once

#include <string>
#include <vector>

struct WidgetInfo {
    std::wstring id;   // folder name under %APPDATA%\Overwinlay\widgets
    std::wstring name; // display name from widget.json, or the folder name
    int width = 360;   // default size on the sheet
    int height = 220;
};

std::wstring AppDataDir();  // %APPDATA%\Overwinlay
std::wstring WidgetsDir();  // %APPDATA%\Overwinlay\widgets
std::wstring LayoutPath();  // %APPDATA%\Overwinlay\layout.json
std::wstring SettingsPath();  // %APPDATA%\Overwinlay\settings.json

// Persisted in settings.json. Modifiers use the RegisterHotKey MOD_* bits.
struct AppSettings {
    int hotkeyMods = 0x0003; // MOD_CONTROL | MOD_ALT
    int hotkeyKey = 'O';
    int blur = 42;           // px, 0..80
};

AppSettings ReadSettings();
bool WriteSettings(const AppSettings& settings);

// HKCU\...\Run entry, checked against the live registry so it never goes stale.
bool IsAutostartEnabled();
bool SetAutostartEnabled(bool enabled);

// Creates the widgets folder on first run and drops the bundled clock into it.
void SeedDefaultWidgets();
std::vector<WidgetInfo> ScanWidgets();
std::string ReadLayout();
bool WriteLayout(const std::string& json);
void OpenWidgetsFolder();
