#include "BuiltinFormats.h"
#include "FormatNames.h"
#include "Matchers.h"
#include "models/FolderModel.h"
#include "views/FolderView.h"

namespace Gibson
{
    FileFormat FolderFormat()
    {
        return {std::string(FormatNames::Folder), {Role::Container}, std::make_unique<DirectoryMatcher>(),
            std::make_unique<FolderModel>(Tint{0x8fb0e6, 0x7c9bd0}), std::make_unique<FolderView>()};
    }
}
