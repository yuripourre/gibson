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

    void DoorActions::LockDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        const PeerView* peer = ref ? m_peers.Find(ref->fingerprint) : nullptr;
        if (peer && m_host.Service() && !m_host.IsSelf(ref->fingerprint))
        {
            m_host.Service()->SetIslandLocked(ref->fingerprint, !peer->locked);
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
        // Logging in to it with ssh is the whole of it: this computer's key is what lets it in.
        m_host.Service()->Pair(fingerprint, [this, name, paired = std::move(paired), alive = m_host.Alive()](const PairProgress& progress) {
            if (alive.expired() || !progress.finished)
            {
                return;
            }
            if (progress.accepted)
            {
                paired();
                return;
            }
            ShowAlert(m_app.window->Gtk(), "Not paired with " + name,
                progress.error.empty() ? "ssh did not let this computer in." : SanitizeText(progress.error, MaxNameBytes), {"Close"}, nullptr, nullptr);
        });
    }

    void DoorActions::OpenWeb(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        const PeerView* peer = ref ? m_peers.Find(ref->fingerprint) : nullptr;
        if (!peer || peer->webPort == 0 || peer->address.empty())
        {
            return;
        }
        // The page asks for the PIN shown on that computer; the browser does the rest.
        const std::string url = "https://" + peer->address + ":" + std::to_string(peer->webPort) + "/";
        g_app_info_launch_default_for_uri_async(url.c_str(), nullptr, nullptr, nullptr, nullptr);
    }

    void DoorActions::Register(ActionRegistry& actions)
    {
        actions.Add("peer-open", [this](const std::string& uri) { OpenDoor(uri); });
        actions.Add("peer-pair", [this](const std::string& uri) { OpenDoor(uri); });
        actions.Add("peer-forget", [this](const std::string& uri) { ForgetDoor(uri); });
        actions.Add("peer-lock", [this](const std::string& uri) { LockDoor(uri); });
        actions.Add("peer-block", [this](const std::string& uri) { BlockDoor(uri); });
        actions.Add("peer-web", [this](const std::string& uri) { OpenWeb(uri); });
    }
}
