#pragma once

// The player on this computer for a screen that is showing a picture or a video.
// Double-clicking the screen opens it. Its buttons drive that screen.

#include <functional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

namespace Gibson
{
    struct ShowClip
    {
        // gibson-show:// of the screen.
        std::string uri;
        // The computer's name, shown above the picture.
        std::string title;
        // Images and videos, in the order the screen plays them.
        std::vector<std::string> files;
    };

    // The player at (x, y) in `overlay`'s coordinates. `control` is pause, next,
    // previous, subtitles, or seek:<seconds>, for the screen (not only this window).
    // `pick` opens a file, from the black screen when nothing is showing.
    // `focus` is what a click on the scene does: this window takes focus.
    void OpenShowPlayer(GtkWidget* overlay, double x, double y, const ShowClip& clip, std::function<void(const std::string& command)> control,
        std::function<void()> pick, std::function<void()> focus);
    // A new drop for the screen this player is showing. Does nothing if it is another screen, or none is open.
    void RefreshShowPlayer(const ShowClip& clip);
    void CloseShowPlayer();
    // Closes it when it is showing `uri`.
    void CloseShowPlayerFor(const std::string& uri);
    bool ShowPlayerOpen();
}
