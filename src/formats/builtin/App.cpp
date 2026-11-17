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
            std::make_unique<BlockModel>(Tint{0x7a76ff, 0x6f6bff}), std::make_unique<FileView>()};
    }
}
