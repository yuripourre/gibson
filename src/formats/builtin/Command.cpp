#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "models/MonolithModel.h"
#include "views/CommandView.h"

namespace Gibson
{
    FileFormat CommandFormat()
    {
        return {std::string(FormatNames::Command), {Role::Command}, nullptr,
            std::make_unique<MonolithModel>(Tint{0x3a4458, 0x2a3242, 0x2fb872, 0x3ee08a}), std::make_unique<CommandView>()};
    }
}
