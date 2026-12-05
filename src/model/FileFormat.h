#pragma once

// A file format, in three parts that can be mixed and matched:
//
//   FormatMatcher  how a file is recognized (by mime type, name, being a folder)
//   FormatModel    what it looks like: its 3D shape and colors
//   FormatView     how it shows itself: hover text and context menu
//
// plus FormatTraits for how the app treats it. Formats live in a
// FormatRegistry; the built-in ones are in the formats package.

#include "Entry.h"
#include "Shape.h"
#include "VecMath.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // What the matchers see of a file.
    struct FileFacts
    {
        std::string_view mime;
        std::string_view name;
        bool directory{};
    };

    // How the app treats entries of a format.
    enum class Role
    {
        // Opened with its default application.
        File,
        // Entered as a room; listed first.
        Container,
        // A web address (world only).
        Link,
        // A shell command run in a terminal (world only).
        Command,
        // A 3D icon with nothing assigned yet (world only).
        Unassigned,
        // The way out of a room or the world, not something to rename or move.
        Gateway,
    };

    struct FormatTraits
    {
        Role role{Role::File};
        // Show a thumbnail of the file (cached, or the file itself) as a billboard.
        bool thumbnail{};
        // Show the app's icon as a billboard (launchers).
        bool appIcon{};

        // What the app does with an entry of this format. Callers ask these
        // instead of comparing roles, so a new role changes only this place.
        // Entered as a room (folders, and the way out of one).
        bool OpensAsRoom() const { return role == Role::Container || role == Role::Gateway; }
        // A folder: listed first, a place to put things.
        bool IsFolder() const { return role == Role::Container; }
        // Double-click runs it in a terminal.
        bool Runs() const { return role == Role::Command; }
        // Waits for the user to assign something to it.
        bool AwaitsAssignment() const { return role == Role::Unassigned; }
        // Can be moved, renamed and given another look.
        bool Draggable() const { return role != Role::Gateway; }
        bool ChangeableLook() const { return Draggable(); }
    };

    struct FormatColors
    {
        Vec3 body;
        Vec3 accent;
    };

    class FormatMatcher
    {
    public:
        virtual ~FormatMatcher() = default;
        // How well `file` fits: 0 not at all; among formats, the highest wins.
        virtual int Score(const FileFacts& file) const = 0;
    };

    class FormatModel
    {
    public:
        virtual ~FormatModel() = default;
        // The entry's 3D model, centered on the origin.
        virtual void Build(const Entry& entry, Shape& shape) const = 0;
        virtual FormatColors Colors(bool dark) const = 0;
    };

    // Where an entry is shown, which changes what can be done with it.
    enum class Place
    {
        World,
        Room,
    };

    // A context menu entry: its label (with a mnemonic) and the window action
    // it activates ("open" for "scene.open"). `uri`, when set, is what the
    // action runs on instead of whatever was right-clicked.
    struct MenuItem
    {
        std::string label;
        std::string action;
        std::string uri;

        MenuItem() = default;
        MenuItem(std::string label, std::string action, std::string uri = {})
            : label(std::move(label))
            , action(std::move(action))
            , uri(std::move(uri))
        {
        }
    };
    using MenuSection = std::vector<MenuItem>;
    using Menu = std::vector<MenuSection>;

    // What a view may need besides the entry.
    struct ViewContext
    {
        // Wall-clock seconds.
        double now{};
        // Command objects: the command line, and how its last run is going
        // (empty when it never ran).
        std::string commandLine;
        std::string commandStatus;
    };

    class FormatView
    {
    public:
        virtual ~FormatView() = default;
        // The hover card's text.
        virtual std::string Describe(const Entry& entry, const ViewContext& context) const = 0;
        // The context menu on an entry of this format.
        virtual Menu ItemMenu(Place place) const = 0;
    };

    struct FileFormat
    {
        // Unique, lowercase: "image", "folder", "link".
        std::string name;
        FormatTraits traits;
        std::unique_ptr<FormatMatcher> matcher;
        std::unique_ptr<FormatModel> model;
        std::unique_ptr<FormatView> view;
    };
}
