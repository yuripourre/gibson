#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/MonolithModel.h"
#include "views/CommandView.h"

namespace Gibson
{
    FileFormat CommandFormat()
    {
        return {std::string(FormatNames::Command), {Role::Command}, nullptr,
            std::make_unique<MonolithModel>(Tint{0x4a4d55, 0x4a4e57, 0x6cc48f, 0x7fd6a0}), std::make_unique<CommandView>()};
    }
}
