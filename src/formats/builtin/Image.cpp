#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Shows the picture as a billboard above the block.
    FileFormat ImageFormat()
    {
        return {"image", {Role::File, true}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{}, {"image/"}, {}}),
            std::make_unique<BlockModel>(Tint{0xf2a6b5, 0xd98e9c}), std::make_unique<FileView>()};
    }
}
