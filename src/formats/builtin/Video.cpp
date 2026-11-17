#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    FileFormat VideoFormat()
    {
        return {"video", {}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{}, {"video/"}, {}}),
            std::make_unique<BlockModel>(Tint{0x9d6bff, 0x9a5cff}), std::make_unique<FileView>()};
    }
}
