#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Anything no other format claims.
    FileFormat OtherFormat()
    {
        return {std::string(FormatNames::Other), {}, nullptr, std::make_unique<BlockModel>(Tint{0xd2cdc5, 0xaaa59e}),
            std::make_unique<FileView>()};
    }
}
