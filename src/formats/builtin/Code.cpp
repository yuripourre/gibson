#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Source, markup, data and binaries.
    FileFormat CodeFormat()
    {
        MimeMatcher::Rules rules;
        rules.exact = {"application/json", "application/javascript", "text/javascript", "application/x-shellscript", "text/html", "text/css",
            "application/xml", "text/xml", "application/x-yaml", "application/toml", "application/x-executable", "application/x-sharedlib",
            "application/sql", "application/x-php"};
        rules.prefixes = {"text/x-"};
        return {"code", {}, std::make_unique<MimeMatcher>(std::move(rules)), std::make_unique<BlockModel>(Tint{0x3f80ff, 0x2f74ff}),
            std::make_unique<FileView>()};
    }
}
