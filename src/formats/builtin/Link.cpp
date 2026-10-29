#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/PylonModel.h"
#include "views/LinkView.h"

namespace Gibson
{
    FileFormat LinkFormat()
    {
        return {std::string(FormatNames::Link), {Role::Link}, nullptr, std::make_unique<PylonModel>(Tint{0xc9d4dc, 0x9aa6b0, 0x7cc4e4, 0x6fb8d9}),
            std::make_unique<LinkView>()};
    }
}
