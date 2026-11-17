#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/GatewayModel.h"
#include "views/GatewayView.h"

namespace Gibson
{
    // Folder-blue posts under a gold threshold and roof.
    FileFormat GatewayFormat()
    {
        return {std::string(FormatNames::Gateway), {Role::Gateway}, nullptr, std::make_unique<GatewayModel>(Tint{0x34b4f5, 0x2fb8ff}),
            std::make_unique<GatewayView>()};
    }
}
