#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/BlockModel.h"
#include "views/UnassignedView.h"

namespace Gibson
{
    FileFormat UnassignedFormat()
    {
        return {std::string(FormatNames::Unassigned), {Role::Unassigned}, nullptr, std::make_unique<BlockModel>(Tint{0x8a95ad, 0x55607a, 0xb3c0d8, 0x8fa0c0}),
            std::make_unique<UnassignedView>()};
    }
}
