#pragma once

#include "AppContext.h"
#include "ShareHost.h"
#include "ShareService.h"
#include "ShellBridge.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // A modal-free message with buttons (the first is the default for closing);
    // `chosen` gets the button's index, or -1 when dismissed. `cancel` closes it.
    void ShowAlert(GtkWindow* parent, const std::string& title, const std::string& detail, const std::vector<std::string>& buttons,
        GCancellable* cancel, std::function<void(int)> chosen);

    // What the other computers say to the user: shell notifications with
    // buttons (a dialog when the shell cannot show them), and the answers
    // that come back.
    class ShareNotifier
    {
    public:
        ShareNotifier(AppContext& app, ShareHost& host);

        // Starts listening for button presses on notifications.
        void Start();

        // A notification with buttons ({id, label}); `chosen` gets the id pressed ("decline" when dismissed).
        // `shown` gets the notification's id when the shell showed it.
        void Note(const std::string& title, const std::string& body, std::vector<std::pair<std::string, std::string>> actions,
            std::function<void(const std::string& action)> chosen, std::function<void(uint32_t id)> shown = nullptr);
        // A stranger wants to pair: asks, then calls `answer`.
        void AskToPair(const PairPrompt& prompt, std::function<void(bool)> answer);
        // Files arrived in our share.
        void OnReceived(const std::string& sender, int count, const std::string& folder);
        // A paired computer started a command here.
        void OnRemoteRun(const std::string& sender, const std::string& name);
        // A paired computer is showing a picture or a video on this screen.
        void OnShowing(const std::string& sender, const std::string& summary);
        // A paired computer started a generation job here (`job` tells it from
        // the others running beside it); its progress and its end update that
        // job's own notification.
        void OnGenerating(const std::string& job, const std::string& sender, const std::string& label);
        void OnGenProgress(const std::string& job, const std::string& sender, const std::string& label, float progress, const std::string& message);
        void OnGenEnded(const std::string& job, const std::string& sender, const std::string& label, const std::string& outcome);

    private:
        // A job's notification: its id once shown, and when it last changed.
        struct GenNote
        {
            std::string title;
            uint32_t id{};
            int64_t updatedAt{};
            int percent{-1};
            // A number of its own, so a notification shown late lands on its job.
            uint64_t serial{};
        };
        std::map<std::string, GenNote> m_gen;
        uint64_t m_genSerial{};
        AppContext& m_app;
        ShareHost& m_host;
        NotificationWatch m_notifications;
        std::map<uint32_t, std::function<void(const std::string&)>> m_handlers;
    };
}
