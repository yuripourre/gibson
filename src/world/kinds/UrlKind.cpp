#include "kinds/BuiltinKinds.h"

#include "FormatNames.h"
#include "Uris.h"

namespace Gibson
{
    namespace
    {
        // A web address, shown by its host.
        class UrlKind : public ObjectKind
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Url; }
            void Describe(const WorldObject& object, Entry& entry, const FormatRegistry& formats) const override
            {
                entry.name = HostOf(object.target);
                entry.format = formats.ByName(FormatNames::Link);
            }
        };
    }

    std::unique_ptr<ObjectKind> MakeUrlKind()
    {
        return std::make_unique<UrlKind>();
    }
}
