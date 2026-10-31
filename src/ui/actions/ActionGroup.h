#pragma once

#include "ActionRegistry.h"

#include <gtk/gtk.h>

namespace Gibson
{
    constexpr const char* SceneActionGroup = "scene";

    // Puts every registered action on `widget` as "scene.<name>". `menuUri`
    // says what the open context menu is about, when an action runs. The
    // registry and whatever `menuUri` reads must outlive the widget.
    void InstallActions(GtkWidget* widget, const ActionRegistry& registry, std::function<std::string()> menuUri);
}
