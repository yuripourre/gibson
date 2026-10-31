#include "Walking.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "Navigator.h"

#include <iostream>

namespace Gibson
{
    void ToggleWalk(AppContext& app)
    {
        if (app.navigator->Busy())
        {
            return;
        }
        app.camera.SetWalking(!app.camera.Walking());
        std::cout << (app.camera.Walking() ? "walking" : "orbiting") << std::endl;
        app.highlights->SetHover(-1);
        app.frames->Animate();
    }

    void RegisterWalkAction(ActionRegistry& actions, AppContext& app)
    {
        actions.Add("walk", [&app](const std::string&) { ToggleWalk(app); });
    }
}
