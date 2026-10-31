#pragma once

#include "kinds/ObjectKind.h"

#include <memory>
#include <vector>

namespace Gibson
{
    class ObjectKindRegistry
    {
    public:
        void Add(std::unique_ptr<ObjectKind> kind);
        // Null when no kind has this id.
        const ObjectKind* Find(std::string_view id) const;
        bool Knows(std::string_view id) const { return Find(id) != nullptr; }
        // The kind of an object; a path when its id is not known.
        const ObjectKind& Of(const WorldObject& object) const;
        const ObjectKind& Of(std::string_view id) const;
        // `id` when it is known, else the path kind's id.
        std::string Resolve(std::string_view id) const;

    private:
        std::vector<std::unique_ptr<ObjectKind>> m_kinds;
    };

    // Path, url, command and unassigned.
    ObjectKindRegistry MakeBuiltinKinds();
    // The one the world uses unless it is given another.
    const ObjectKindRegistry& BuiltinKinds();
}
