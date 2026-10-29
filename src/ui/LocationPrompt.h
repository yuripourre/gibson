#pragma once

#include "AppContext.h"

#include <functional>
#include <string>

namespace Gibson
{
    // Go to Folder: asks for a path (relative to `cwd`, ~ allowed, Tab
    // completes), checks it exists (asking again, with the text to fix, when
    // it does not), and says where it leads (DestinationFor).
    class LocationPrompt
    {
    public:
        using Chosen = std::function<void(const std::string& folderUri, const std::string& focusUri)>;

        explicit LocationPrompt(AppContext& app)
            : m_app{app}
        {
        }

        // `here` is where the user is (a folder uri, or empty for the world:
        // relative paths then start from Home). `retry` is text that was not found.
        void Ask(const std::string& here, const std::string& retry, Chosen chosen);

    private:
        AppContext& m_app;
    };
}
