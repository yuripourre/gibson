#include "OpenWindows.h"

namespace Gibson
{
    namespace
    {
        // The shell names an app by its desktop file ("org.mozilla.firefox"); its
        // systemd unit may use the short name it was started by ("firefox").
        bool SameApp(const std::string& windowApp, const std::string& appId)
        {
            if (windowApp == appId)
            {
                return true;
            }
            const size_t dot = windowApp.rfind('.');
            return dot != std::string::npos && windowApp.compare(dot + 1, std::string::npos, appId) == 0;
        }
    }

    std::vector<const OpenWindow*> WindowsOf(const std::vector<OpenWindow>& windows, const std::string& appId)
    {
        std::vector<const OpenWindow*> found;
        if (appId.empty())
        {
            return found;
        }
        for (const OpenWindow& window : windows)
        {
            if (SameApp(window.appId, appId))
            {
                found.push_back(&window);
            }
        }
        return found;
    }
}
