#pragma once

#include "AppContext.h"

#include <string>

namespace Gibson
{
    // Running command objects in a terminal.
    class CommandActions
    {
    public:
        explicit CommandActions(AppContext& app);

        // Runs the command object with this id; a card says why when it cannot.
        void RunCommand(const std::string& id);

    private:
        AppContext& m_app;
    };
}
