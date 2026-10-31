#pragma once

// A kind of world object: what it is called in world.ini, what it keeps
// there beyond the common keys, how it is known in the scene, and how it
// shows up as an entry. The world, the file format lookups and the app ask
// the kind instead of switching on a type, so a new kind is one new class.

#include "Entry.h"
#include "FormatRegistry.h"
#include "WorldObject.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    // The keys of one [object N] group that the common loader did not take.
    using ObjectFields = std::map<std::string, std::string>;

    class ObjectKind
    {
    public:
        virtual ~ObjectKind() = default;

        // The type= line in world.ini, and WorldObject::kind.
        virtual std::string_view Id() const = 0;

        // True when `target` names what it points at, so that adding the same
        // thing again selects the existing object (paths, urls).
        virtual bool HasTarget() const { return true; }
        // True when its entry comes from looking the file up on disk.
        virtual bool FileBacked() const { return false; }

        // What it is known by in the scene.
        virtual std::string Uri(const WorldObject& object) const { return object.target; }
        // Fills what the kind decides about its entry: the format, and a default name.
        virtual void Describe(const WorldObject& object, Entry& entry, const FormatRegistry& formats) const = 0;

        // What "copy path" puts on the clipboard: nothing special (nullopt:
        // the file's path), or this text (empty: nothing to copy).
        virtual std::optional<std::string> CopyText(const WorldObject& object) const
        {
            return object.target;
        }

        // The kind's own keys: Load takes (erases) the ones it owns from
        // `fields`; Save adds them. Common keys are not seen here.
        virtual void Load(ObjectFields&, WorldObject&) const {}
        virtual void Save(const WorldObject&, ObjectFields&) const {}
    };
}
