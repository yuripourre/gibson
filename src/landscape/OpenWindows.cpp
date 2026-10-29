#include "OpenWindows.h"

namespace Gibson
{
    std::vector<const OpenWindow*> WindowsOf(const std::vector<OpenWindow>& windows, const std::string& appId)
    {
        std::vector<const OpenWindow*> found;
        if (appId.empty())
        {
            return found;
        }
        for (const OpenWindow& window : windows)
        {
            if (window.appId == appId)
            {
                found.push_back(&window);
            }
        }
        return found;
    }
}
