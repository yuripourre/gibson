#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    FileFormat VideoFormat()
    {
        return {"video", {}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{}, {"video/"}, {}}),
            std::make_unique<BlockModel>(Tint{0xc2a5ec, 0xa98fd4}), std::make_unique<FileView>()};
    }
}
