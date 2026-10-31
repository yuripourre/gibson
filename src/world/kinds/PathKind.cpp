#include "kinds/BuiltinKinds.h"

namespace Gibson
{
    namespace
    {
        // A file or folder: its entry is read from the disk.
        class PathKind : public ObjectKind
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Path; }
            bool FileBacked() const override { return true; }
            void Describe(const WorldObject&, Entry&, const FormatRegistry&) const override {}
            // The file's own path is copied.
            std::optional<std::string> CopyText(const WorldObject&) const override { return std::nullopt; }
        };
    }

    std::unique_ptr<ObjectKind> MakePathKind()
    {
        return std::make_unique<PathKind>();
    }
}
