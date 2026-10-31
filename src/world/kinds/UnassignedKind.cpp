#include "kinds/BuiltinKinds.h"

#include "FormatNames.h"
#include "WorldEntries.h"

namespace Gibson
{
    namespace
    {
        constexpr const char* DefaultName = "Icon";

        // A 3D model icon waiting to be given something to point at.
        class UnassignedKind : public ObjectKind
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Unassigned; }
            bool HasTarget() const override { return false; }
            std::string Uri(const WorldObject& object) const override { return UnassignedUri(object.id); }
            void Describe(const WorldObject& object, Entry& entry, const FormatRegistry& formats) const override
            {
                entry.format = formats.ByName(FormatNames::Unassigned);
                entry.name = object.name.empty() ? DefaultName : object.name;
            }
            // Nothing to copy.
            std::optional<std::string> CopyText(const WorldObject&) const override { return std::string{}; }
        };
    }

    std::unique_ptr<ObjectKind> MakeUnassignedKind()
    {
        return std::make_unique<UnassignedKind>();
    }
}
