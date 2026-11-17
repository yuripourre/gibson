#include "BuiltinFormats.h"
#include "Matchers.h"
#include "models/BlockModel.h"
#include "views/FileView.h"

namespace Gibson
{
    // Text, PDFs and office documents.
    FileFormat DocumentFormat()
    {
        MimeMatcher::Rules rules;
        rules.exact = {"application/pdf", "text/plain", "text/markdown", "application/rtf", "application/epub+zip", "text/csv",
            "application/msword"};
        rules.prefixes = {"application/vnd.oasis.opendocument", "application/vnd.openxmlformats-officedocument", "application/vnd.ms-"};
        return {"document", {}, std::make_unique<MimeMatcher>(std::move(rules)), std::make_unique<BlockModel>(Tint{0x34c47a, 0x2fcf7a}),
            std::make_unique<FileView>()};
    }
}
