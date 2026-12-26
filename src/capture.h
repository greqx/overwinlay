// Copyright (c) 2026 Greg
#pragma once

#include <windows.h>
#include <string>

struct BlurFrame {
    std::string base64; // JPEG bytes, base64-encoded; empty if capture failed
    int width = 0;
    int height = 0;
};

// Grabs the given monitor rectangle, shrinks it by half and encodes it as JPEG.
// The result is meant to be blurred with CSS, so detail does not matter.
BlurFrame CaptureScreenForBlur(const RECT& area);
