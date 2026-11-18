#include "ShellIcon.h"

#include "WinPort.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace Gibson
{
    namespace
    {
        HICON ExtractIcon(const std::wstring& path, int size)
        {
            HICON icon = nullptr;
            // Straight from the program's resources, scaled from its best size.
            if (SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, static_cast<UINT>(MAKELONG(size, 16))) == S_OK && icon != nullptr)
            {
                return icon;
            }
            // A shortcut, or a program without icons: what Explorer shows for it.
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            SHFILEINFOW info{};
            if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON) != 0)
            {
                icon = info.hIcon;
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
            return icon;
        }

        // Draws `icon` into a fresh top-down 32-bit DIB, returned as BGRA rows.
        bool Draw(HICON icon, int size, UINT flags, std::vector<uint8_t>& out)
        {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = size;
            info.bmiHeader.biHeight = -size;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            HDC dc = CreateCompatibleDC(nullptr);
            void* bits = nullptr;
            HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap == nullptr || bits == nullptr)
            {
                DeleteDC(dc);
                return false;
            }
            const size_t bytes = static_cast<size_t>(size) * size * 4;
            std::memset(bits, 0, bytes);
            const HGDIOBJ previous = SelectObject(dc, bitmap);
            const bool drawn = DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, flags) != FALSE;
            GdiFlush();
            out.assign(static_cast<const uint8_t*>(bits), static_cast<const uint8_t*>(bits) + bytes);
            SelectObject(dc, previous);
            DeleteObject(bitmap);
            DeleteDC(dc);
            return drawn;
        }
    }

    GdkPixbuf* ShellIconPixbuf(const std::string& path, int size)
    {
        const HICON icon = ExtractIcon(Widen(path), size);
        if (icon == nullptr)
        {
            return nullptr;
        }
        std::vector<uint8_t> color;
        const bool drawn = Draw(icon, size, DI_NORMAL, color);
        bool hasAlpha = false;
        for (size_t i = 3; i < color.size(); i += 4)
        {
            hasAlpha = hasAlpha || color[i] != 0;
        }
        // An old icon without alpha: its mask says what is see-through (white).
        std::vector<uint8_t> mask;
        if (drawn && !hasAlpha && !Draw(icon, size, DI_MASK, mask))
        {
            mask.clear();
        }
        DestroyIcon(icon);
        if (!drawn)
        {
            return nullptr;
        }

        GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, size, size);
        if (pixbuf == nullptr)
        {
            return nullptr;
        }
        guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
        const int stride = gdk_pixbuf_get_rowstride(pixbuf);
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                const size_t at = (static_cast<size_t>(y) * size + x) * 4;
                const uint8_t b = color[at], g = color[at + 1], r = color[at + 2];
                uint8_t a = color[at + 3];
                if (!hasAlpha)
                {
                    a = mask.empty() || mask[at] == 0 ? 255 : 0;
                }
                guchar* out = pixels + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
                // DrawIconEx leaves alpha premultiplied.
                const auto straight = [&](uint8_t c) -> guchar {
                    return hasAlpha && a != 0 ? static_cast<guchar>(std::min(255, c * 255 / a)) : c;
                };
                out[0] = a != 0 ? straight(r) : 0;
                out[1] = a != 0 ? straight(g) : 0;
                out[2] = a != 0 ? straight(b) : 0;
                out[3] = a;
            }
        }
        return pixbuf;
    }
}
