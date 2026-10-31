#include "BuiltinFormats.h"

namespace Gibson
{
    FormatRegistry MakeBuiltinFormats()
    {
        FormatRegistry formats{OtherFormat()};
        formats.Add(FolderFormat());
        formats.Add(ImageFormat());
        formats.Add(VideoFormat());
        formats.Add(AudioFormat());
        formats.Add(DocumentFormat());
        formats.Add(CodeFormat());
        formats.Add(ArchiveFormat());
        formats.Add(AppFormat());
        formats.Add(LinkFormat());
        formats.Add(CommandFormat());
        formats.Add(UnassignedFormat());
        formats.Add(GatewayFormat());
        return formats;
    }
}
