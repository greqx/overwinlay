// Copyright (c) 2026 Greg
#pragma once

#include <windows.h>
#include <string>

// Каталог exe, а не текущий каталог процесса: программа запускается из ярлыка, автозагрузки и установщика.
// MAX_PATH хватает для обычной установки; более длинный путь GetModuleFileNameW молча обрежет.
inline std::wstring ModuleDir()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring result(path, length);
    const size_t slash = result.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
        return {};
    return result.substr(0, slash);
}

inline std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty())
        return {};
    // Первый вызов только считает длину. Буфер выделяем ровно под символы: при явной длине MultiByteToWideChar не пишет завершающий ноль.
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

inline std::string WideToUtf8(const std::wstring& text)
{
    if (text.empty())
        return {};
    // Как и при чтении, длина считается заранее, а std::string хранит размер сам и нулевой байт в конце не нужен.
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return {};
    std::string utf8(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), length,
                        nullptr, nullptr);
    return utf8;
}
