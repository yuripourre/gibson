#include "ShowPlayer.h"

#include "ContextMenu.h"
#include "sharing/ShowPreview.h"

#include <algorithm>
#include <memory>

namespace Gibson
{
    namespace
    {
        constexpr int PlayerPreviewWidth = 480;
        constexpr int PlayerPreviewHeight = 270;
        // Keeps a long name from pushing the clock off the title row.
        constexpr int PlayerTitleChars = 24;
        constexpr const char* PauseIcon = "media-playback-pause-symbolic";
        constexpr const char* PlayIcon = "media-playback-start-symbolic";
        constexpr gint64 SecondsPerMinute = 60;
        constexpr gint64 SecondsPerHour = 60 * SecondsPerMinute;
        constexpr double SliderStepSeconds = 1;
        // The clock only shows whole seconds, so it does not need every frame.
        constexpr guint ClockIntervalMs = 200;

        struct OpenPlayer
        {
            GtkWidget* overlay{};
            GtkWidget* panel{};
            GtkWidget* title{};
            GtkWidget* picture{};
            GtkWidget* caption{};
            GtkWidget* empty{};
            GtkWidget* pause{};
            GtkWidget* timeline{};
            GtkWidget* controls{};
            GtkWidget* previous{};
            GtkWidget* next{};
            GtkWidget* subtitles{};
            GtkWidget* scale{};
            GtkWidget* time{};
            GtkMediaStream* stream{};
            guint clock{};
            std::string uri;
            std::vector<std::string> files;
            int index{};
            int shownSecond{-1};
            int dragX{};
            int dragY{};
            int dragW{};
            int dragH{};
            double pointerX{};
            double pointerY{};
            gint64 shownDuration{};
            bool paused{};
            // The slider's button is down. The clock must not write the range until it is up.
            bool holding{};
            int holdEpoch{};
            int seekEpoch{};
            bool scaleTimed{};
            std::function<void(const std::string&)> control;
            std::function<void()> pick;
            std::function<void()> focus;
        };

        OpenPlayer* g_player{};

        struct Press
        {
            OpenPlayer* open{};
            const char* command{};
        };

        bool PlayerDark(GtkWidget* overlay)
        {
            for (GtkWidget* child = gtk_widget_get_first_child(overlay); child != nullptr; child = gtk_widget_get_next_sibling(child))
            {
                if (gtk_widget_has_css_class(child, "light"))
                {
                    return false;
                }
                if (gtk_widget_has_css_class(child, "dark"))
                {
                    return true;
                }
            }
            return true;
        }

        void FollowStream(OpenPlayer* open);

        bool CurrentIsImage(const OpenPlayer* open)
        {
            return open->index >= 0 && open->index < static_cast<int>(open->files.size()) && ShowPreviewIsImage(open->files[static_cast<size_t>(open->index)]);
        }

        void ShowChrome(OpenPlayer* open)
        {
            const bool image = CurrentIsImage(open);
            const bool video = !image && open->index >= 0 && open->index < static_cast<int>(open->files.size());
            const bool several = open->files.size() > 1;
            gtk_widget_set_visible(open->timeline, video);
            gtk_widget_set_visible(open->time, video);
            gtk_widget_set_visible(open->pause, video);
            gtk_widget_set_visible(open->subtitles, video);
            gtk_widget_set_visible(open->previous, several);
            gtk_widget_set_visible(open->next, several);
            gtk_widget_set_visible(open->controls, video || several);
        }

        void Load(OpenPlayer* open)
        {
            const bool has = open->index >= 0 && open->index < static_cast<int>(open->files.size());
            gtk_widget_set_visible(open->empty, !has);
            if (!has)
            {
                if (open->stream != nullptr)
                {
                    gtk_media_stream_pause(open->stream);
                    gtk_media_file_clear(GTK_MEDIA_FILE(open->stream));
                }
                gtk_picture_set_paintable(GTK_PICTURE(open->picture), nullptr);
                gtk_picture_set_filename(GTK_PICTURE(open->picture), nullptr);
                gtk_label_set_text(GTK_LABEL(open->caption), "");
                ShowChrome(open);
                FollowStream(open);
                return;
            }
            const std::string& path = open->files[static_cast<size_t>(open->index)];
            g_autofree char* base = g_path_get_basename(path.c_str());
            gtk_label_set_text(GTK_LABEL(open->caption), base);
            if (ShowPreviewIsImage(path))
            {
                if (open->stream != nullptr)
                {
                    gtk_media_stream_pause(open->stream);
                    gtk_media_file_clear(GTK_MEDIA_FILE(open->stream));
                }
                gtk_picture_set_paintable(GTK_PICTURE(open->picture), nullptr);
                gtk_picture_set_filename(GTK_PICTURE(open->picture), path.c_str());
                ShowChrome(open);
                FollowStream(open);
                return;
            }
            if (open->stream == nullptr)
            {
                open->stream = gtk_media_file_new();
                gtk_media_stream_set_muted(open->stream, TRUE);
            }
            gtk_picture_set_filename(GTK_PICTURE(open->picture), nullptr);
            gtk_media_file_set_filename(GTK_MEDIA_FILE(open->stream), path.c_str());
            gtk_picture_set_paintable(GTK_PICTURE(open->picture), GDK_PAINTABLE(open->stream));
            gtk_media_stream_set_playing(open->stream, !open->paused);
            ShowChrome(open);
            FollowStream(open);
        }

        std::string Clock(gint64 micros)
        {
            if (micros < 0)
            {
                micros = 0;
            }
            const gint64 total = micros / G_USEC_PER_SEC;
            const gint64 hours = total / SecondsPerHour;
            const gint64 minutes = (total % SecondsPerHour) / SecondsPerMinute;
            const gint64 seconds = total % SecondsPerMinute;
            char text[16];
            if (hours > 0)
            {
                g_snprintf(text, sizeof text, "%lld:%02lld:%02lld", static_cast<long long>(hours), static_cast<long long>(minutes), static_cast<long long>(seconds));
            }
            else
            {
                g_snprintf(text, sizeof text, "%lld:%02lld", static_cast<long long>(minutes), static_cast<long long>(seconds));
            }
            return text;
        }

        std::string TimeText(gint64 at, gint64 duration)
        {
            return Clock(at) + " / " + Clock(duration);
        }

        void ShowTime(OpenPlayer* open, gint64 at, gint64 duration)
        {
            gtk_label_set_text(GTK_LABEL(open->time), TimeText(at, duration).c_str());
        }

        void FollowStream(OpenPlayer* open)
        {
            if (open->holding || open->scale == nullptr)
            {
                return;
            }
            const bool video = open->stream != nullptr && !CurrentIsImage(open);
            const gint64 duration = video ? gtk_media_stream_get_duration(open->stream) : 0;
            const bool timed = duration > 0;
            if (timed != open->scaleTimed)
            {
                open->scaleTimed = timed;
                gtk_widget_set_sensitive(open->scale, timed);
            }
            if (!timed)
            {
                if (open->shownSecond != 0 || open->shownDuration != 0)
                {
                    open->shownSecond = 0;
                    open->shownDuration = 0;
                    gtk_range_set_range(GTK_RANGE(open->scale), 0, SliderStepSeconds);
                    gtk_range_set_value(GTK_RANGE(open->scale), 0);
                    ShowTime(open, 0, 0);
                }
                return;
            }
            const gint64 at = gtk_media_stream_get_timestamp(open->stream);
            const int second = static_cast<int>(at / G_USEC_PER_SEC);
            if (second == open->shownSecond && duration == open->shownDuration)
            {
                return;
            }
            open->shownSecond = second;
            open->shownDuration = duration;
            const double seconds = static_cast<double>(duration) / G_USEC_PER_SEC;
            gtk_range_set_range(GTK_RANGE(open->scale), 0, std::max(seconds, SliderStepSeconds));
            gtk_range_set_value(GTK_RANGE(open->scale), second);
            ShowTime(open, at, duration);
        }

        void CommitSeek(OpenPlayer* open)
        {
            if (CurrentIsImage(open) || open->scale == nullptr)
            {
                return;
            }
            const double seconds = gtk_range_get_value(GTK_RANGE(open->scale));
            if (open->stream != nullptr && gtk_media_stream_is_seekable(open->stream))
            {
                gtk_media_stream_seek(open->stream, static_cast<gint64>(seconds * G_USEC_PER_SEC));
            }
            if (open->control)
            {
                open->control(std::string("seek:") + std::to_string(static_cast<int>(seconds)));
            }
        }

        gboolean OnClock(gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open)
            {
                return G_SOURCE_REMOVE;
            }
            FollowStream(open);
            return G_SOURCE_CONTINUE;
        }

        // Seek after the scale has let go of the pointer. Seeking inside the release
        // still sits under that grab and locks the desktop.
        struct PendingSeek
        {
            OpenPlayer* open{};
            int holdEpoch{};
            int seekEpoch{};
        };

        void SeekWhenReleased(OpenPlayer* open)
        {
            open->seekEpoch++;
            auto* pending = new PendingSeek{open, open->holdEpoch, open->seekEpoch};
            g_idle_add_once([](gpointer data) {
                std::unique_ptr<PendingSeek> pending{static_cast<PendingSeek*>(data)};
                OpenPlayer* open = pending->open;
                if (g_player != open || open->holdEpoch != pending->holdEpoch || open->seekEpoch != pending->seekEpoch)
                {
                    return;
                }
                open->holding = false;
                CommitSeek(open);
            }, pending);
        }

        void OnScaleValue(GtkRange* range, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open || !open->holding)
            {
                return;
            }
            const gint64 duration = open->stream != nullptr ? gtk_media_stream_get_duration(open->stream) : 0;
            ShowTime(open, static_cast<gint64>(gtk_range_get_value(range) * G_USEC_PER_SEC), duration);
        }

        gboolean OnSliderButton(GtkEventControllerLegacy*, GdkEvent* event, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open)
            {
                return FALSE;
            }
            const GdkEventType type = gdk_event_get_event_type(event);
            if (type == GDK_BUTTON_PRESS && gdk_button_event_get_button(event) == GDK_BUTTON_PRIMARY)
            {
                open->holding = true;
                open->holdEpoch++;
            }
            else if (type == GDK_BUTTON_RELEASE && gdk_button_event_get_button(event) == GDK_BUTTON_PRIMARY && open->holding)
            {
                SeekWhenReleased(open);
            }
            else if (type == GDK_GRAB_BROKEN)
            {
                open->holding = false;
                open->holdEpoch++;
            }
            return FALSE;
        }

        gboolean OnScrub(GtkRange*, GtkScrollType, double value, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open)
            {
                return TRUE;
            }
            const gint64 duration = open->stream != nullptr ? gtk_media_stream_get_duration(open->stream) : 0;
            ShowTime(open, static_cast<gint64>(value * G_USEC_PER_SEC), duration);
            return FALSE;
        }

        bool SurfacePoint(GtkEventController* controller, double& x, double& y)
        {
            GdkEvent* event = gtk_event_controller_get_current_event(controller);
            return event != nullptr && gdk_event_get_position(event, &x, &y) != FALSE;
        }

        void OnMoveBegin(GtkGestureDrag* gesture, double, double, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open || !SurfacePoint(GTK_EVENT_CONTROLLER(gesture), open->pointerX, open->pointerY))
            {
                return;
            }
            open->dragX = gtk_widget_get_margin_start(open->panel);
            open->dragY = gtk_widget_get_margin_top(open->panel);
            open->dragW = gtk_widget_get_width(open->panel);
            open->dragH = gtk_widget_get_height(open->panel);
        }

        void OnMoveUpdate(GtkGestureDrag* gesture, double, double, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            double x = 0;
            double y = 0;
            if (g_player != open || open->dragW <= 0 || !SurfacePoint(GTK_EVENT_CONTROLLER(gesture), x, y))
            {
                return;
            }
            const int boundsW = gtk_widget_get_width(open->overlay);
            const int boundsH = gtk_widget_get_height(open->overlay);
            const int left = std::clamp(open->dragX + static_cast<int>(x - open->pointerX), 0, std::max(0, boundsW - open->dragW));
            const int top = std::clamp(open->dragY + static_cast<int>(y - open->pointerY), 0, std::max(0, boundsH - open->dragH));
            if (left == gtk_widget_get_margin_start(open->panel) && top == gtk_widget_get_margin_top(open->panel))
            {
                return;
            }
            gtk_widget_set_margin_start(open->panel, left);
            gtk_widget_set_margin_top(open->panel, top);
        }

        void AttachMove(GtkWidget* handle, OpenPlayer* open)
        {
            gtk_widget_add_css_class(handle, "handle");
            GtkGesture* drag = gtk_gesture_drag_new();
            gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag), GDK_BUTTON_PRIMARY);
            g_signal_connect(drag, "drag-begin", G_CALLBACK(OnMoveBegin), open);
            g_signal_connect(drag, "drag-update", G_CALLBACK(OnMoveUpdate), open);
            gtk_widget_add_controller(handle, GTK_EVENT_CONTROLLER(drag));
        }

        // Focus after the click, once the button has let go of the pointer.
        // Doing it inside the press holds that grab across a window roundtrip and the desktop locks.
        void RequestFocus(OpenPlayer* open)
        {
            if (g_player != open || !open->focus)
            {
                return;
            }
            auto* focus = new std::function<void()>(open->focus);
            g_idle_add_once([](gpointer data) {
                std::unique_ptr<std::function<void()>> focus{static_cast<std::function<void()>*>(data)};
                if (*focus)
                {
                    (*focus)();
                }
            }, focus);
        }

        gboolean OnPlayerClick(GtkEventControllerLegacy*, GdkEvent* event, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (gdk_event_get_event_type(event) == GDK_BUTTON_RELEASE)
            {
                RequestFocus(open);
            }
            return FALSE;
        }

        void OnPick(GtkButton*, gpointer data)
        {
            auto* open = static_cast<OpenPlayer*>(data);
            if (g_player != open || !open->files.empty() || !open->pick)
            {
                return;
            }
            open->pick();
        }

        void SetPauseIcon(OpenPlayer* open)
        {
            gtk_button_set_icon_name(GTK_BUTTON(open->pause), open->paused ? PlayIcon : PauseIcon);
        }

        void Command(OpenPlayer* open, const std::string& command)
        {
            if (command == "pause")
            {
                open->paused = !open->paused;
                if (open->stream != nullptr && !CurrentIsImage(open))
                {
                    gtk_media_stream_set_playing(open->stream, !open->paused);
                }
                SetPauseIcon(open);
            }
            else if (command == "next" || command == "previous")
            {
                if (!open->files.empty())
                {
                    const int last = static_cast<int>(open->files.size()) - 1;
                    const int index = std::clamp(open->index + (command == "next" ? 1 : -1), 0, last);
                    if (index != open->index)
                    {
                        open->index = index;
                        open->paused = false;
                        SetPauseIcon(open);
                        Load(open);
                    }
                }
            }
            if (open->control)
            {
                open->control(command);
            }
        }

        void OnPress(GtkButton*, gpointer data)
        {
            auto* press = static_cast<Press*>(data);
            if (g_player != press->open)
            {
                return;
            }
            Command(press->open, press->command);
        }

        GtkWidget* ControlButton(OpenPlayer* open, const char* icon, const char* command, const char* tip)
        {
            GtkWidget* button = gtk_button_new_from_icon_name(icon);
            gtk_widget_set_tooltip_text(button, tip);
            auto* press = new Press{open, command};
            g_signal_connect_data(button, "clicked", G_CALLBACK(OnPress), press, [](gpointer data, GClosure*) { delete static_cast<Press*>(data); }, static_cast<GConnectFlags>(0));
            return button;
        }
    }

    bool ShowPlayerOpen()
    {
        return g_player != nullptr;
    }

    void CloseShowPlayer()
    {
        if (g_player == nullptr)
        {
            return;
        }
        OpenPlayer* open = g_player;
        g_player = nullptr;
        if (open->clock != 0)
        {
            g_source_remove(open->clock);
            open->clock = 0;
        }
        // Hide and drop the stream after the click's pointer grab is gone.
        // Doing it here, inside the close button, leaves that grab held and the desktop locks.
        g_idle_add_once([](gpointer data) {
            auto* open = static_cast<OpenPlayer*>(data);
            if (open->scale != nullptr)
            {
                g_signal_handlers_disconnect_by_data(open->scale, open);
            }
            if (open->empty != nullptr)
            {
                g_signal_handlers_disconnect_by_data(open->empty, open);
            }
            if (open->stream != nullptr)
            {
                gtk_media_stream_pause(open->stream);
                gtk_picture_set_paintable(GTK_PICTURE(open->picture), nullptr);
                g_object_unref(open->stream);
                open->stream = nullptr;
            }
            GtkWidget* panel = open->panel;
            delete open;
            if (panel != nullptr && gtk_widget_get_parent(panel) != nullptr)
            {
                gtk_widget_unparent(panel);
            }
        }, open);
    }

    void CloseShowPlayerFor(const std::string& uri)
    {
        if (g_player != nullptr && g_player->uri == uri)
        {
            CloseShowPlayer();
        }
    }

    void RefreshShowPlayer(const ShowClip& clip)
    {
        if (g_player == nullptr || g_player->uri != clip.uri)
        {
            return;
        }
        g_player->files = clip.files;
        g_player->index = 0;
        g_player->paused = false;
        if (!clip.title.empty())
        {
            gtk_label_set_text(GTK_LABEL(g_player->title), clip.title.c_str());
        }
        SetPauseIcon(g_player);
        g_player->shownSecond = -1;
        g_player->shownDuration = 0;
        g_player->scaleTimed = false;
        Load(g_player);
        FollowStream(g_player);
    }

    void OpenShowPlayer(GtkWidget* overlay, double x, double y, const ShowClip& clip, std::function<void(const std::string& command)> control,
        std::function<void()> pick, std::function<void()> focus)
    {
        CloseShowPlayer();
        if (overlay == nullptr)
        {
            return;
        }

        auto* open = new OpenPlayer{};
        open->overlay = overlay;
        open->uri = clip.uri;
        open->files = clip.files;
        open->control = std::move(control);
        open->pick = std::move(pick);
        open->focus = std::move(focus);

        GtkWidget* panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
        open->panel = panel;
        gtk_widget_add_css_class(panel, "gibson-card");
        gtk_widget_add_css_class(panel, "gibson-player");
        gtk_widget_add_css_class(panel, PlayerDark(overlay) ? "dark" : "light");
        gtk_widget_set_halign(panel, GTK_ALIGN_START);
        gtk_widget_set_valign(panel, GTK_ALIGN_START);
        // The picture and the slider want to grow. Left on, the panel fills
        // whatever space remains, so dragging it changes its size.
        gtk_widget_set_hexpand(panel, FALSE);
        gtk_widget_set_vexpand(panel, FALSE);
        GtkEventController* click = gtk_event_controller_legacy_new();
        gtk_event_controller_set_propagation_phase(click, GTK_PHASE_CAPTURE);
        g_signal_connect(click, "event", G_CALLBACK(OnPlayerClick), open);
        gtk_widget_add_controller(panel, click);

        GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        AttachMove(header, open);
        open->title = gtk_label_new(clip.title.empty() ? "Screen" : clip.title.c_str());
        gtk_widget_add_css_class(open->title, "title");
        gtk_label_set_xalign(GTK_LABEL(open->title), 0);
        gtk_label_set_ellipsize(GTK_LABEL(open->title), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(open->title, TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(open->title), PlayerTitleChars);
        gtk_widget_set_tooltip_text(open->title, "Drag to move");
        gtk_box_append(GTK_BOX(header), open->title);
        open->time = gtk_label_new("0:00 / 0:00");
        gtk_widget_add_css_class(open->time, "time");
        gtk_widget_add_css_class(open->time, "detail");
        gtk_widget_set_visible(open->time, FALSE);
        gtk_box_append(GTK_BOX(header), open->time);
        GtkWidget* hide = gtk_button_new_from_icon_name("window-close-symbolic");
        gtk_widget_set_tooltip_text(hide, "Hide");
        g_signal_connect(hide, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { CloseShowPlayer(); }), nullptr);
        gtk_box_append(GTK_BOX(header), hide);
        gtk_box_append(GTK_BOX(panel), header);

        GtkWidget* frame = gtk_overlay_new();
        gtk_widget_add_css_class(frame, "screen");
        gtk_widget_set_size_request(frame, PlayerPreviewWidth, PlayerPreviewHeight);
        open->picture = gtk_picture_new();
        gtk_picture_set_content_fit(GTK_PICTURE(open->picture), GTK_CONTENT_FIT_CONTAIN);
        gtk_picture_set_can_shrink(GTK_PICTURE(open->picture), TRUE);
        gtk_widget_set_hexpand(open->picture, FALSE);
        gtk_widget_set_vexpand(open->picture, FALSE);
        gtk_overlay_set_child(GTK_OVERLAY(frame), open->picture);
        open->empty = gtk_button_new_with_label("Open a file");
        gtk_widget_add_css_class(open->empty, "picker");
        gtk_widget_set_halign(open->empty, GTK_ALIGN_FILL);
        gtk_widget_set_valign(open->empty, GTK_ALIGN_FILL);
        gtk_widget_set_hexpand(open->empty, TRUE);
        gtk_widget_set_vexpand(open->empty, TRUE);
        gtk_widget_set_tooltip_text(open->empty, "Open a file");
        g_signal_connect(open->empty, "clicked", G_CALLBACK(OnPick), open);
        gtk_overlay_add_overlay(GTK_OVERLAY(frame), open->empty);
        gtk_box_append(GTK_BOX(panel), frame);

        open->caption = gtk_label_new("");
        gtk_widget_add_css_class(open->caption, "detail");
        gtk_label_set_xalign(GTK_LABEL(open->caption), 0);
        gtk_label_set_ellipsize(GTK_LABEL(open->caption), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(open->caption), 48);
        gtk_box_append(GTK_BOX(panel), open->caption);

        open->scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, SliderStepSeconds, SliderStepSeconds);
        open->timeline = open->scale;
        gtk_scale_set_draw_value(GTK_SCALE(open->scale), FALSE);
        gtk_widget_set_hexpand(open->scale, TRUE);
        g_signal_connect(open->scale, "change-value", G_CALLBACK(OnScrub), open);
        g_signal_connect(open->scale, "value-changed", G_CALLBACK(OnScaleValue), open);
        GtkEventController* slider = gtk_event_controller_legacy_new();
        gtk_event_controller_set_propagation_phase(slider, GTK_PHASE_CAPTURE);
        g_signal_connect(slider, "event", G_CALLBACK(OnSliderButton), open);
        gtk_widget_add_controller(open->scale, slider);
        gtk_box_append(GTK_BOX(panel), open->scale);

        open->controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        GtkWidget* controls = open->controls;
        gtk_widget_set_halign(controls, GTK_ALIGN_CENTER);
        open->previous = ControlButton(open, "media-skip-backward-symbolic", "previous", "Previous");
        gtk_box_append(GTK_BOX(controls), open->previous);
        open->pause = ControlButton(open, PauseIcon, "pause", "Pause");
        gtk_box_append(GTK_BOX(controls), open->pause);
        open->next = ControlButton(open, "media-skip-forward-symbolic", "next", "Next");
        gtk_box_append(GTK_BOX(controls), open->next);
        open->subtitles = ControlButton(open, "media-view-subtitles-symbolic", "subtitles", "Subtitles");
        gtk_box_append(GTK_BOX(controls), open->subtitles);
        gtk_box_append(GTK_BOX(panel), controls);

        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), panel);
        Load(open);
        int width = 0;
        int height = 0;
        gtk_widget_measure(panel, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &width, nullptr, nullptr);
        gtk_widget_measure(panel, GTK_ORIENTATION_VERTICAL, width, nullptr, &height, nullptr, nullptr);
        const MenuOrigin origin = MenuOriginAt(static_cast<int>(x), static_cast<int>(y), width, height, gtk_widget_get_width(overlay), gtk_widget_get_height(overlay));
        gtk_widget_set_margin_start(panel, origin.x);
        gtk_widget_set_margin_top(panel, origin.y);

        g_player = open;
        g_player->clock = g_timeout_add(ClockIntervalMs, OnClock, g_player);
    }
}
