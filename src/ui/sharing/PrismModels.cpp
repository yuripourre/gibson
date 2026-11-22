#include "sharing/PrismModels.h"

#include "CpuModelActions.h"
#include "FrameLoop.h"
#include "ShareUri.h"

#include <iostream>

namespace Gibson
{
    namespace
    {
        // What an older Gibson answers a request it does not know.
        bool TooOld(const std::string& error)
        {
            return error.find("unknown request") != std::string::npos;
        }
    }

    PrismModels::PrismModels(AppContext& app, ShareHost& host, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_notifier{notifier}
    {
    }

    void PrismModels::Start()
    {
        ShareService* service = m_host.Service();
        if (service == nullptr)
        {
            return;
        }
        // Read on a connection's thread: the store reads the file, nothing shared.
        const ModelStore* store = &m_app.models;
        service->SetPrismMeshReader([store](const std::string& key) { return store->Bytes(key); });
        service->SetLocalPrismModel(m_local);
    }

    void PrismModels::SetLocal(const std::string& key)
    {
        m_local = key;
        if (ShareService* service = m_host.Service())
        {
            service->SetLocalPrismModel(key);
        }
    }

    void PrismModels::OnPeers(const std::vector<PeerView>& peers)
    {
        std::map<std::string, std::string> keys;
        for (const PeerView& peer : peers)
        {
            if (!peer.paired || peer.self || peer.prismModel.empty())
            {
                continue;
            }
            const std::string& key = peer.prismModel;
            keys[peer.fingerprint] = key;
            const auto before = m_keys.find(peer.fingerprint);
            if (before != m_keys.end() && before->second != key)
            {
                // A new choice: one that failed before may be asked again.
                m_failed.erase(before->second);
            }
            if (Reachable(peer) && !m_app.models.Has(key) && !m_fetching.count(key) && !m_failed.count(key))
            {
                Fetch(peer.fingerprint, key);
            }
        }
        m_keys = std::move(keys);
        Draw();
    }

    void PrismModels::Fetch(const std::string& fingerprint, const std::string& key)
    {
        ShareService* service = m_host.Service();
        if (service == nullptr)
        {
            return;
        }
        m_fetching.insert(key);
        service->FetchPrismMesh(fingerprint, key, [this, key, alive = m_host.Alive()](bool ok, std::vector<uint8_t> mesh, const std::string& error) {
            if (alive.expired())
            {
                return;
            }
            m_fetching.erase(key);
            if (!ok || !m_app.models.Adopt(key, mesh))
            {
                std::cerr << "prism model " << key.substr(0, 12) << ": " << (ok ? "not a sound mesh" : error) << std::endl;
                m_failed.insert(key);
                return;
            }
            Draw();
        });
    }

    void PrismModels::Draw()
    {
        std::map<std::string, std::shared_ptr<const ModelMesh>> meshes;
        for (const auto& [fingerprint, key] : m_keys)
        {
            if (m_app.models.Has(key))
            {
                if (auto mesh = m_app.models.Get(key))
                {
                    meshes[fingerprint] = std::move(mesh);
                }
            }
        }
        m_app.landscape.SetPeerCpuModels(std::move(meshes));
        if (m_app.frames)
        {
            m_app.frames->Invalidate();
        }
    }

    void PrismModels::OnSet(const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh)
    {
        if (!m_apply)
        {
            return;
        }
        if (key.empty())
        {
            m_apply({});
            m_notifier.Note("Plain prism", sender + " took the model off this computer's CPU prism.", {}, nullptr);
            return;
        }
        if (!m_app.models.Adopt(key, mesh) || !m_apply(key))
        {
            m_notifier.Note("Could not use the model", "The model " + sender + " sent for this computer's CPU prism could not be read.", {}, nullptr);
            return;
        }
        m_notifier.Note("New model on the prism", sender + " set the model on this computer's CPU prism.", {}, nullptr);
    }

    void PrismModels::SetOn(const std::string& fingerprint, const std::string& key)
    {
        ShareService* service = m_host.Service();
        if (service == nullptr)
        {
            return;
        }
        std::vector<uint8_t> mesh = key.empty() ? std::vector<uint8_t>{} : m_app.models.Bytes(key);
        if (!key.empty() && mesh.empty())
        {
            m_notifier.Note("Could not set the model", "That model is too big for a prism.", {}, nullptr);
            return;
        }
        service->SetPeerPrism(fingerprint, key, std::move(mesh), [this, alive = m_host.Alive()](bool ok, const std::string& error) {
            if (alive.expired() || ok)
            {
                // It tells its new key itself (PRISMMODEL), and we draw it then.
                return;
            }
            m_notifier.Note("Could not set the model",
                TooOld(error) ? "That computer's Gibson is too old for it; update it first." : error, {}, nullptr);
        });
    }

    void PrismModels::Register(ActionRegistry& actions)
    {
        actions.Add("peer-cpu-model-set", [this](const std::string& uri) {
            const auto ref = ParseShareUri(uri);
            if (!ref)
            {
                return;
            }
            PickPrismModel(m_app, "Model for Its CPU Prism", [this, fingerprint = ref->fingerprint, alive = m_host.Alive()](const std::string& key) {
                if (!alive.expired())
                {
                    SetOn(fingerprint, key);
                }
            });
        });
        actions.Add("peer-cpu-model-clear", [this](const std::string& uri) {
            if (const auto ref = ParseShareUri(uri))
            {
                SetOn(ref->fingerprint, {});
            }
        });
    }
}
