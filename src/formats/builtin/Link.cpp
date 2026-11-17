#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/PylonModel.h"
#include "views/LinkView.h"

namespace Gibson
{
    FileFormat LinkFormat()
    {
        return {std::string(FormatNames::Link), {Role::Link}, nullptr, std::make_unique<PylonModel>(Tint{0xb3c0d8, 0x8fa0c0, 0x1fa8e0, 0x3fe6ff}),
            std::make_unique<LinkView>()};
    }
}
