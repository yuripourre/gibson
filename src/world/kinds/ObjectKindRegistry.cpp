#include "kinds/ObjectKindRegistry.h"

#include "kinds/BuiltinKinds.h"

#include <cassert>

namespace Gibson
{
    void ObjectKindRegistry::Add(std::unique_ptr<ObjectKind> kind)
    {
        m_kinds.push_back(std::move(kind));
    }

    const ObjectKind* ObjectKindRegistry::Find(std::string_view id) const
    {
        for (const auto& kind : m_kinds)
        {
            if (kind->Id() == id)
            {
                return kind.get();
            }
        }
        return nullptr;
    }

    const ObjectKind& ObjectKindRegistry::Of(std::string_view id) const
    {
        if (const ObjectKind* kind = Find(id))
        {
            return *kind;
        }
        const ObjectKind* fallback = Find(ObjectKinds::Path);
        assert(fallback != nullptr && "a registry needs a path kind");
        return *fallback;
    }

    const ObjectKind& ObjectKindRegistry::Of(const WorldObject& object) const
    {
        return Of(object.kind);
    }

    std::string ObjectKindRegistry::Resolve(std::string_view id) const
    {
        return std::string{Of(id).Id()};
    }

    ObjectKindRegistry MakeBuiltinKinds()
    {
        ObjectKindRegistry kinds;
        kinds.Add(MakePathKind());
        kinds.Add(MakeUrlKind());
        kinds.Add(MakeCommandKind());
        kinds.Add(MakeUnassignedKind());
        return kinds;
    }

    const ObjectKindRegistry& BuiltinKinds()
    {
        static const ObjectKindRegistry kinds = MakeBuiltinKinds();
        return kinds;
    }
}
