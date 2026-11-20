#pragma once

// A QR code for a short text, as rows of dark/light modules.

#include <string>
#include <vector>

namespace Gibson
{
    struct QrMatrix
    {
        int size{};
        std::vector<bool> dark; // size * size, row by row
        bool At(int x, int y) const { return x >= 0 && y >= 0 && x < size && y < size && dark[static_cast<size_t>(y * size + x)]; }
    };

    // Empty (size 0) when the text is too long for a code.
    QrMatrix MakeQr(const std::string& text);
}
