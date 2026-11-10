#include "ShareNotifier.h"

#include "Names.h"
#include "Navigator.h"
#include "ShareFiles.h"

#include <memory>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxOpenHandlers = 32;
        constexpr unsigned HandlerLifetimeSeconds = PairPromptSeconds + 5;
        constexpr const char* AcceptAction = "accept";
        constexpr const char* DeclineAction = "decline";
        constexpr const char* ShowAction = "show";
        constexpr int FirstButton = 0;
        constexpr int FirstAction = 1;

        struct AlertJob
        {
            std::function<void(int)> chosen;
        };

        struct Expiry
        {
            std::map<uint32_t, std::function<void(const std::string&)>>* handlers;
            uint32_t id;
            std::weak_ptr<int> alive;
        };
    }

    void ShowAlert(GtkWindow* parent, const std::string& title, const std::string& detail, const std::vector<std::string>& buttons,
        GCancellable* cancel, std::function<void(int)> chosen)
    {
        GtkAlertDialog* dialog = gtk_alert_dialog_new("%s", title.c_str());
        gtk_alert_dialog_set_detail(dialog, detail.c_str());
        std::vector<const char*> labels;
        for (const std::string& button : buttons)
        {
            labels.push_back(button.c_str());
        }
        labels.push_back(nullptr);
        gtk_alert_dialog_set_buttons(dialog, labels.data());
        gtk_alert_dialog_set_cancel_button(dialog, FirstButton);
        gtk_alert_dialog_set_default_button(dialog, static_cast<int>(buttons.size()) - 1);
        auto* job = new AlertJob{std::move(chosen)};
        gtk_alert_dialog_choose(dialog, parent, cancel,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<AlertJob> job{static_cast<AlertJob*>(data)};
                g_autoptr(GError) error = nullptr;
                const int index = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, &error);
                if (job->chosen)
                {
                    job->chosen(error ? -1 : index);
                }
            },
            job);
        g_object_unref(dialog);
    }

    ShareNotifier::ShareNotifier(AppContext& app, ShareHost& host)
        : m_app{app}
        , m_host{host}
    {
    }

    void ShareNotifier::Start()
    {
        m_notifications.Start([this](uint32_t id, const std::string& action) {
            const auto handler = m_handlers.find(id);
            if (handler != m_handlers.end())
            {
                auto run = std::move(handler->second);
                m_handlers.erase(handler);
                if (run)
                {
                    run(action);
                }
            }
        });
    }

    void ShareNotifier::AskToPair(const PairPrompt& prompt, std::function<void(bool)> answer)
    {
        const std::string name = SanitizeText(prompt.name, MaxPeerNameBytes);
        const std::string body = "Code " + prompt.code + ". Accept only if this computer shows the same code. Paired computers can browse "
            "your shared folder and send you files.";
        auto reply = std::make_shared<std::function<void(bool)>>(std::move(answer));
        Note("“" + name + "” wants to pair", body, {{AcceptAction, "Pair"}, {DeclineAction, "Decline"}},
            [reply](const std::string& action) { (*reply)(action == AcceptAction); });
    }

    void ShareNotifier::OnReceived(const std::string& sender, int count, const std::string& folder)
    {
        const std::string name = SanitizeText(sender, MaxPeerNameBytes);
        const std::string what = count == 1 ? "1 file" : std::to_string(count) + " files";
        Note("Files from " + name, what + " saved in your shared folder.", {{ShowAction, "Show"}}, [this, folder](const std::string& action) {
            if (action == ShowAction)
            {
                m_app.navigator->GoToFolder(PathUri(folder));
            }
        });
    }

    void ShareNotifier::OnRemoteRun(const std::string& sender, const std::string& name)
    {
        const std::string computer = SanitizeText(sender, MaxPeerNameBytes);
        const std::string what = name.empty() ? "a terminal" : SanitizeText(name, MaxNameBytes);
        Note("“" + computer + "” is running a command here", what, {}, nullptr);
    }

    void ShareNotifier::OnGenerating(const std::string& sender, const std::string& label)
    {
        const std::string computer = SanitizeText(sender, MaxPeerNameBytes);
        Note("Generating " + SanitizeText(label, MaxNameBytes) + " for " + computer, "A paired computer asked for it; the job runs in the background.", {}, nullptr);
    }

    void ShareNotifier::Note(const std::string& title, const std::string& body, std::vector<std::pair<std::string, std::string>> actions,
        std::function<void(const std::string& action)> chosen)
    {
        std::vector<std::string> flat;
        for (const auto& [id, label] : actions)
        {
            flat.push_back(id);
            flat.push_back(label);
        }
        auto handler = std::make_shared<std::function<void(const std::string&)>>(std::move(chosen));
        Notify(title, body, flat, [this, title, body, actions, handler, alive = m_host.Alive()](bool shown, uint32_t id) {
            if (alive.expired())
            {
                return;
            }
            if (shown)
            {
                if (actions.empty() || !*handler)
                {
                    return;
                }
                if (m_handlers.size() >= MaxOpenHandlers)
                {
                    m_handlers.erase(m_handlers.begin());
                }
                m_handlers[id] = *handler;
                g_timeout_add_seconds(HandlerLifetimeSeconds, [](gpointer data) -> gboolean {
                    std::unique_ptr<Expiry> job{static_cast<Expiry*>(data)};
                    if (!job->alive.expired())
                    {
                        job->handlers->erase(job->id);
                    }
                    return G_SOURCE_REMOVE;
                }, new Expiry{&m_handlers, id, alive});
                return;
            }
            // No notification support in the running shell: a window instead,
            // where closing it means declining.
            std::vector<std::string> buttons{"Close"};
            for (const auto& action : actions)
            {
                buttons.push_back(action.second);
            }
            ShowAlert(nullptr, title, body, buttons, nullptr, [actions, handler](int index) {
                if (!*handler)
                {
                    return;
                }
                const bool known = index >= FirstAction && index <= static_cast<int>(actions.size());
                (*handler)(known ? actions[static_cast<size_t>(index - FirstAction)].first : std::string(DeclineAction));
            });
        });
    }
}
