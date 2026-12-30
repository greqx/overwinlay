// Copyright (c) 2026 Greg
#pragma once

#include <windows.h>
#include <string>

struct BlurFrame {
    std::string base64; // байты JPEG в base64; пусто, если снимок не удался
    int width = 0;      // ширина уменьшенного кадра, вдвое меньше области монитора
    int height = 0;     // высота уменьшенного кадра
};

// Снимает заданный прямоугольник монитора, уменьшает его вдвое и кодирует в JPEG.
// Результат размывается через CSS, поэтому мелкие детали не важны.
BlurFrame CaptureScreenForBlur(const RECT& area);
