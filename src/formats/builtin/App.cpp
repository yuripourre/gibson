#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Desktop launchers: the app's icon on top.
    FileFormat AppFormat()
    {
        return {"app", {Role::File, false, true}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{"application/x-desktop"}, {}, {}}),
            std::make_unique<BlockModel>(Tint{0xb7c2f2, 0x9ca8dc}), std::make_unique<FileView>()};
    }
}
