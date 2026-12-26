// Copyright (c) 2026 Greg
#include "capture.h"
#include "com_ptr.h"

#include <initguid.h>
#include <wincodec.h>

#include <cstdint>

namespace {

std::string Base64Encode(const BYTE* data, size_t size)
{
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string out;
    out.reserve((size + 2) / 3 * 4);

    size_t i = 0;
    for (; i + 3 <= size; i += 3) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += kAlphabet[(v >> 6) & 63];
        out += kAlphabet[v & 63];
    }
    if (size - i == 1) {
        const uint32_t v = uint32_t(data[i]) << 16;
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += "==";
    } else if (size - i == 2) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += kAlphabet[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

} // namespace

BlurFrame CaptureScreenForBlur(const RECT& area)
{
    BlurFrame frame;

    const int srcWidth = area.right - area.left;
    const int srcHeight = area.bottom - area.top;
    if (srcWidth <= 0 || srcHeight <= 0)
        return frame;

    const int dstWidth = (srcWidth + 1) / 2;
    const int dstHeight = (srcHeight + 1) / 2;

    HDC screen = GetDC(nullptr);
    if (!screen)
        return frame;

    void* pixels = nullptr;
    HDC memory = CreateCompatibleDC(screen);

    // WIC copies the DIB pixels in CreateBitmapFromMemory below, so the DIB has to outlive
    // every early return before that point.
    struct DibSection {
        HBITMAP handle = nullptr;
        ~DibSection()
        {
            if (handle)
                DeleteObject(handle);
        }
    } dib;

    if (memory) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = dstWidth;
        info.bmiHeader.biHeight = -dstHeight; // top-down
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        dib.handle = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    }

    bool captured = false;
    if (dib.handle && pixels) {
        HGDIOBJ old = SelectObject(memory, dib.handle);
        SetStretchBltMode(memory, HALFTONE);
        SetBrushOrgEx(memory, 0, 0, nullptr);
        captured = StretchBlt(memory, 0, 0, dstWidth, dstHeight, screen,
                              area.left, area.top, srcWidth, srcHeight, SRCCOPY) != 0;
        GdiFlush();
        SelectObject(memory, old);
    }
    if (memory)
        DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    if (!captured)
        return frame;

    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.Put()))))
        return frame;

    ComPtr<IWICBitmap> source;
    if (FAILED(factory->CreateBitmapFromMemory(dstWidth, dstHeight, GUID_WICPixelFormat32bppBGR,
                                               dstWidth * 4, dstWidth * dstHeight * 4,
                                               static_cast<BYTE*>(pixels), source.Put())))
        return frame;

    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.Put())))
        return frame;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.Put())))
        return frame;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)))
        return frame;

    ComPtr<IWICBitmapFrameEncode> imageFrame;
    ComPtr<IPropertyBag2> options;
    if (FAILED(encoder->CreateNewFrame(imageFrame.Put(), options.Put())))
        return frame;

    if (options) {
        PROPBAG2 option{};
        option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT value;
        VariantInit(&value);
        value.vt = VT_R4;
        value.fltVal = 0.82f;
        options->Write(1, &option, &value);
    }

    if (FAILED(imageFrame->Initialize(options.Get())))
        return frame;
    if (FAILED(imageFrame->SetSize(dstWidth, dstHeight)))
        return frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(imageFrame->SetPixelFormat(&format)))
        return frame;
    if (FAILED(imageFrame->WriteSource(source.Get(), nullptr)))
        return frame;
    if (FAILED(imageFrame->Commit()))
        return frame;
    if (FAILED(encoder->Commit()))
        return frame;

    STATSTG stat{};
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)))
        return frame;

    HGLOBAL global = nullptr;
    if (FAILED(GetHGlobalFromStream(stream.Get(), &global)) || !global)
        return frame;

    void* bytes = GlobalLock(global);
    if (!bytes)
        return frame;

    frame.base64 = Base64Encode(static_cast<const BYTE*>(bytes), static_cast<size_t>(stat.cbSize.QuadPart));
    frame.width = dstWidth;
    frame.height = dstHeight;
    GlobalUnlock(global);
    return frame;
}
