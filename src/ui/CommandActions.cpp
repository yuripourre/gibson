#include "CommandActions.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "Uris.h"
#include "WorldEntries.h"

#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr float CardLift = 0.25f;
        constexpr const char* AlreadyRunning = "already running";
    }

    CommandActions::CommandActions(AppContext& app)
        : m_app{app}
    {
    }

    void CommandActions::RunCommand(const std::string& id)
    {
        const WorldObject* object = m_app.world.Find(id);
        if (object == nullptr || object->kind != ObjectKinds::Command)
        {
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        const std::string error = m_app.commands.Run(id, object->name, object->command, ExpandHome(object->cwd), G_APP_LAUNCH_CONTEXT(context));
        if (error.empty())
        {
            return;
        }
        std::cerr << "cannot run " << object->name << ": " << error << std::endl;
        const int index = m_app.scene.IndexOf(CommandUri(id));
        if (index >= 0)
        {
            m_app.highlights->CancelCard();
            const WindowPoint at = m_app.frames->ScreenPoint(m_app.scene.Anchor(index) + Vec3{0, CardLift, 0});
            m_app.window->ShowCard(object->name, error == AlreadyRunning ? "Already running in a terminal" : "Cannot run: " + error, at.x, at.y);
        }
    }
}
