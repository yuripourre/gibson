#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    FileFormat AudioFormat()
    {
        return {"audio", {}, std::make_unique<MimeMatcher>(MimeMatcher::Rules{{}, {"audio/"}, {}}),
            std::make_unique<BlockModel>(Tint{0xff8240, 0xff7a3c}), std::make_unique<FileView>()};
    }
}
