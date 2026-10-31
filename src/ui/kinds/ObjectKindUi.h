#pragma once

#include "WorldObject.h"

#include <gtk/gtk.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // What the dialog is for.
    enum class AskMode
    {
        // A new object of this kind.
        Add,
        // Changing one that exists.
        Edit,
        // Turning an unassigned icon into this kind.
        Assign,
    };

    using AskDone = std::function<void(WorldObject)>;

    // How the user makes and changes objects of one kind, matching the
    // world's ObjectKind of the same id. The kinds with an "add-<id>" or an
    // "assign-<id>" menu action get it from this: register a new one in
    // MakeBuiltinKindUis() and its dialogs and actions follow.
    class ObjectKindUi
    {
    public:
        virtual ~ObjectKindUi() = default;
        virtual std::string_view Id() const = 0;
        // Whether `Ask` can do this (a path is picked with a file dialog, not asked for).
        virtual bool CanAsk(AskMode mode) const = 0;
        // Shows the dialog for `seed` (the object so far; `shown` is the name on screen) and
        // calls `done` with the object to keep. Nothing is called when the user cancels.
        virtual void Ask(GtkWindow* window, AskMode mode, const WorldObject& seed, const std::string& shown, AskDone done) const = 0;
    };

    class ObjectKindUiRegistry
    {
    public:
        // Adds a kind's UI; one for an id already taken is refused.
        bool Add(std::unique_ptr<ObjectKindUi> ui);
        // Null when this kind has no UI.
        const ObjectKindUi* Find(std::string_view id) const;
        std::vector<const ObjectKindUi*> All() const;

    private:
        std::map<std::string, std::unique_ptr<ObjectKindUi>, std::less<>> m_uis;
    };

    ObjectKindUiRegistry MakeBuiltinKindUis();
}
