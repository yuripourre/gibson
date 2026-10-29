#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Compressed archives, disk images and packages.
    FileFormat ArchiveFormat()
    {
        MimeMatcher::Rules rules;
        rules.exact = {"application/zip", "application/x-tar", "application/gzip", "application/x-compressed-tar", "application/x-7z-compressed",
            "application/vnd.rar", "application/x-rar", "application/x-xz", "application/x-bzip2", "application/x-bzip2-compressed-tar",
            "application/x-xz-compressed-tar", "application/zstd", "application/x-zstd-compressed-tar", "application/x-cd-image",
            "application/x-rpm", "application/vnd.debian.binary-package", "application/java-archive", "application/vnd.flatpak.ref",
            "application/vnd.appimage"};
        return {"archive", {}, std::make_unique<MimeMatcher>(std::move(rules)), std::make_unique<BlockModel>(Tint{0xe6d08c, 0xcbb878}),
            std::make_unique<FileView>()};
    }
}
