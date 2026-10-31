#pragma once

// The formats gibson knows out of the box, one file each under builtin/.
//
// To add a format: write builtin/<Name>.cpp returning a FileFormat (a
// matcher, a model and a view, from the ready-made ones under models/ and
// views/ or your own), declare it here, and add it in MakeBuiltinFormats.

#include "FormatRegistry.h"

namespace Gibson
{
    FileFormat OtherFormat();
    FileFormat FolderFormat();
    FileFormat ImageFormat();
    FileFormat VideoFormat();
    FileFormat AudioFormat();
    FileFormat DocumentFormat();
    FileFormat CodeFormat();
    FileFormat ArchiveFormat();
    FileFormat AppFormat();
    // World-only: never matched from a file.
    FileFormat LinkFormat();
    FileFormat CommandFormat();
    FileFormat UnassignedFormat();
    FileFormat GatewayFormat();

    // All of the above, with Other as the fallback.
    FormatRegistry MakeBuiltinFormats();
}
