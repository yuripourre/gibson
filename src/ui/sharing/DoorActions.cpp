#include "DoorActions.h"

#include "Names.h"
#include "Navigator.h"
#include "ShareUri.h"

#include <memory>

namespace Gibson
{
    DoorActions::DoorActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
        , m_notifier{notifier}
    {
    }

    void DoorActions::OpenDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (!service || !ref)
        {
            return;
        }
        if (m_host.IsSelf(ref->fingerprint))
        {
            m_app.navigator->GoToFolder(m_host.OwnShareUri());
            return;
        }
        const std::string fingerprint = ref->fingerprint;
        if (!service->IsPaired(fingerprint))
        {
            Pair(fingerprint, [this, fingerprint] { m_app.navigator->GoToPeer(fingerprint, {}); });
            return;
        }
        const PeerView* peer = m_peers.Find(fingerprint);
        if (peer != nullptr && Reachable(*peer))
        {
            m_app.navigator->GoToPeer(fingerprint, {});
        }
    }

    void DoorActions::PairDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (ref && service && !m_host.IsSelf(ref->fingerprint) && !service->IsPaired(ref->fingerprint))
        {
            Pair(ref->fingerprint, [] {});
        }
    }

    void DoorActions::ForgetDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (ref && m_host.Service() && !m_host.IsSelf(ref->fingerprint))
        {
            m_host.Service()->Forget(ref->fingerprint);
        }
    }

    void DoorActions::BlockDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (ref && m_host.Service() && !m_host.IsSelf(ref->fingerprint))
        {
            m_host.Service()->Block(ref->fingerprint);
        }
    }

    void DoorActions::Pair(const std::string& fingerprint, std::function<void()> paired)
    {
        const std::string name = m_peers.NameOf(fingerprint);
        // The code appears once the other computer has been asked; the same
        // code shows there, and only a match is worth accepting.
        auto cancel = std::shared_ptr<GCancellable>(g_cancellable_new(), [](GCancellable* c) { g_object_unref(c); });
        auto shown = std::make_shared<bool>(false);
        m_host.Service()->Pair(fingerprint, [this, name, paired = std::move(paired), cancel, shown, alive = m_host.Alive()](
                                                const PairProgress& progress) {
            if (alive.expired())
            {
                return;
            }
            if (!progress.finished)
            {
                if (!progress.code.empty() && !*shown)
                {
                    *shown = true;
                    ShowAlert(m_app.window->Gtk(), "Pairing with " + name,
                        "Check that “" + name + "” shows this code, and accept there:\n\n" + progress.code, {"Close"}, cancel.get(), nullptr);
                }
                return;
            }
            g_cancellable_cancel(cancel.get());
            if (progress.accepted)
            {
                paired();
                return;
            }
            ShowAlert(m_app.window->Gtk(), "Not paired with " + name,
                progress.error.empty() ? name + " did not accept." : SanitizeText(progress.error, MaxNameBytes), {"Close"}, nullptr, nullptr);
        });
    }

    void DoorActions::Register(ActionRegistry& actions)
    {
        actions.Add("peer-open", [this](const std::string& uri) { OpenDoor(uri); });
        actions.Add("peer-pair", [this](const std::string& uri) { OpenDoor(uri); });
        actions.Add("peer-forget", [this](const std::string& uri) { ForgetDoor(uri); });
        actions.Add("peer-block", [this](const std::string& uri) { BlockDoor(uri); });
    }
}
