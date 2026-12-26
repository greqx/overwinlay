// Copyright (c) 2026 Greg
#pragma once

constexpr int kHotkeyToggle = 1;
constexpr int kHotkeyEscape = 2;
constexpr int kHotkeyTab = 3;
constexpr int kHotkeySettings = 4;

// Window message to the tray window after the toggle shortcut changed.
constexpr unsigned int kMsgTrayRefresh = 0x8000u + 2; // WM_APP + 2
