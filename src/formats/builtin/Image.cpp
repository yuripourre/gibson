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
            std::make_unique<BlockModel>(Tint{0xff5c9e, 0xff4f9a}), std::make_unique<FileView>()};
    }
}
