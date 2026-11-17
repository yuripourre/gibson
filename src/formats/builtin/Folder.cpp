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
            std::make_unique<FolderModel>(Tint{0x34b4f5, 0x2fb8ff}), std::make_unique<FolderView>()};
    }
}
