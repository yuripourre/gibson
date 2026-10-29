#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    FileFormat AudioFormat()
    {
        return {"audio", {}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{}, {"audio/"}, {}}),
            std::make_unique<BlockModel>(Tint{0xf5c58c, 0xdcae78}), std::make_unique<FileView>()};
    }
}
