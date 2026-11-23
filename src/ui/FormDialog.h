#pragma once

// Small forms: a web link, a command.

#include <gtk/gtk.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct Field
    {
        std::string label;
        std::string initial;
        std::string placeholder;
        bool required{true};
        // A tick box instead of text: `initial` "1" starts it ticked, and its value is "1" or empty.
        bool checkbox{false};
        // Typed text is not shown, and is given as typed (a password: spaces kept).
        bool secret{false};
    };

    // A small form, one entry per field. `done` gets the values in order, or
    // nullopt on cancel; confirming needs every required field filled in.
    void AskForFields(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        std::vector<Field> fields, std::function<void(std::optional<std::vector<std::string>>)> done);
}
