#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/BlockModel.h"
#include "views/UnassignedView.h"

namespace Gibson
{
    FileFormat UnassignedFormat()
    {
        return {std::string(FormatNames::Unassigned), {Role::Unassigned}, nullptr, std::make_unique<BlockModel>(Tint{0x6a6d75, 0x7a7d85, 0x909399, 0xa0a3a9}),
            std::make_unique<UnassignedView>()};
    }
}
