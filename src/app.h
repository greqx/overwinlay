// Copyright (c) 2026 Greg
#pragma once

// Идентификаторы горячих клавиш: приходят в wParam WM_HOTKEY и различают сочетания в Overlay::OnHotkey.
constexpr int kHotkeyToggle = 1;
constexpr int kHotkeyEscape = 2;
constexpr int kHotkeyTab = 3;
constexpr int kHotkeySettings = 4;

// Оконное сообщение окну трея после смены сочетания клавиш.
// Оставляем соседним с kTrayMessage (WM_APP + 1) в main.cpp и не пересекаемся с ним.
constexpr unsigned int kMsgTrayRefresh = 0x8000u + 2; // WM_APP + 2
