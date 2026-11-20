#include "Qr.h"

#include "qrcodegen.hpp"

namespace Gibson
{
    QrMatrix MakeQr(const std::string& text)
    {
        QrMatrix matrix;
        try
        {
            const qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
            matrix.size = code.getSize();
            matrix.dark.resize(static_cast<size_t>(matrix.size * matrix.size));
            for (int y = 0; y < matrix.size; ++y)
            {
                for (int x = 0; x < matrix.size; ++x)
                {
                    matrix.dark[static_cast<size_t>(y * matrix.size + x)] = code.getModule(x, y);
                }
            }
        }
        catch (const std::length_error&)
        {
            matrix = {};
        }
        return matrix;
    }
}
