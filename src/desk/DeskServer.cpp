#include "DeskServer.h"

#include "LocalApi.h"
#include "Names.h"

#include <glib.h>

#include <iostream>

namespace Gibson::Desk
{
    namespace
    {
        constexpr int PollMs = 200;
        // The first message of a connection comes at once, or the connection goes.
        constexpr int64_t GreetingUs = 5 * G_USEC_PER_SEC;
        constexpr const char* Gone = "Gibson's service stopped.";

        Message Reply(const char* kind, uint64_t id, const std::string& verb, Fields args, std::string body = {})
        {
            return Message{kind, id, verb, std::move(args), std::move(body)};
        }

        std::string BytesOf(const std::vector<uint8_t>& bytes)
        {
            return std::string(bytes.begin(), bytes.end());
        }

        std::vector<uint8_t> BytesOf(const std::string& bytes)
        {
            return std::vector<uint8_t>(bytes.begin(), bytes.end());
        }
    }

    // A terminal relayed between a desktop's connection and the stream to the other computer.
    struct Server::Relay
    {
        std::unique_ptr<Channel> local;
        std::shared_ptr<ExecStream> stream;
    };

    ShareCallbacks Server::Forwarding(ShareCallbacks inner)
    {
        ShareCallbacks out;
        out.peersChanged = [this, inner = inner.peersChanged](std::vector<PeerView> peers) {
            TellPeers(peers);
            if (inner)
            {
                inner(std::move(peers));
            }
        };
        out.received = [this, inner = inner.received](const std::string& sender, int count, const std::string& folder) {
            Tell("received", PackArgs(sender, count, folder));
            if (inner)
            {
                inner(sender, count, folder);
            }
        };
        out.watchedChanged = [this, inner = inner.watchedChanged](bool watched) {
            Tell("watched", PackArgs(watched));
            if (inner)
            {
                inner(watched);
            }
        };
        out.shareChanged = [this, inner = inner.shareChanged](const std::string& fingerprint) {
            Tell("share", PackArgs(fingerprint));
            if (inner)
            {
                inner(fingerprint);
            }
        };
        out.remoteRun = [this, inner = inner.remoteRun](const std::string& sender, const std::string& name) {
            Tell("remoterun", PackArgs(sender, name));
            if (inner)
            {
                inner(sender, name);
            }
        };
        out.showing = [this, inner = inner.showing](const std::string& sender, const std::string& summary) {
            Tell("showing", PackArgs(sender, summary));
            if (inner)
            {
                inner(sender, summary);
            }
        };
        out.updateReceived = [this, inner = inner.updateReceived](const std::string& sender, const std::string& archive, bool needsApproval) {
            // One with someone at the screen to say yes is theirs to decide; otherwise the service's own way.
            if (needsApproval && Attached())
            {
                Tell("update", PackArgs(sender, archive, needsApproval));
                return;
            }
            if (inner)
            {
                inner(sender, archive, needsApproval);
            }
        };
        out.generating = [this, inner = inner.generating](const std::string& job, const std::string& sender, const std::string& label) {
            Tell("generating", PackArgs(job, sender, label));
            if (inner)
            {
                inner(job, sender, label);
            }
        };
        out.genProgress = [this, inner = inner.genProgress](const std::string& job, const std::string& sender, const std::string& label, float progress,
                              const std::string& message) {
            Tell("genprogress", PackArgs(job, sender, label, progress, message));
            if (inner)
            {
                inner(job, sender, label, progress, message);
            }
        };
        out.genEnded = [this, inner = inner.genEnded](const std::string& job, const std::string& sender, const std::string& label, const std::string& outcome) {
            Tell("genended", PackArgs(job, sender, label, outcome));
            if (inner)
            {
                inner(job, sender, label, outcome);
            }
        };
        out.prismSet = [this, inner = inner.prismSet](const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh) {
            Tell("prismset", PackArgs(sender, key), BytesOf(mesh));
            if (inner)
            {
                inner(sender, key, mesh);
            }
        };
        return out;
    }

    bool Server::Start(const std::string& path, ShareApi& service)
    {
        if (m_listener >= 0 || !m_alive)
        {
            return false;
        }
        m_listener = ListenPrivate(path);
        if (m_listener < 0)
        {
            return false;
        }
        m_service = &service;
        m_path = path;
        m_stop = false;
        m_acceptor = std::thread([this] { Accept(); });
        return true;
    }

    void Server::Stop()
    {
        m_stop = true;
        if (m_acceptor.joinable())
        {
            m_acceptor.join();
        }
        if (m_listener >= 0)
        {
            CloseLocal(m_listener);
            UnlinkLocal(m_path);
            m_listener = -1;
        }
        m_alive.reset();
        m_pool.Close();
        m_clients.clear();
        {
            std::lock_guard lock{m_relayMutex};
            for (const std::weak_ptr<Relay>& weak : m_relays)
            {
                if (const std::shared_ptr<Relay> relay = weak.lock())
                {
                    relay->local->Close();
                    if (relay->stream)
                    {
                        relay->stream->Close();
                    }
                }
            }
            m_relays.clear();
        }
        m_pool.Wait(5);
        m_service = nullptr;
    }

    std::vector<uint8_t> Server::PrismMesh(const std::string& key) const
    {
        std::lock_guard lock{m_prismMutex};
        return !key.empty() && key == m_prismKey ? m_prismMesh : std::vector<uint8_t>();
    }

    void Server::Accept()
    {
        while (!m_stop)
        {
            if (WaitLocal(m_listener, PollMs) <= 0)
            {
                continue;
            }
            const int fd = AcceptLocal(m_listener);
            if (fd < 0)
            {
                continue;
            }
            if (!FromThisUser(fd))
            {
                CloseLocal(fd);
                continue;
            }
            m_pool.Spawn([this, fd] { Greet(LocalChannel(fd)); });
        }
    }

    void Server::Greet(std::unique_ptr<Channel> channel)
    {
        channel->SetReadDeadline(g_get_monotonic_time() + GreetingUs);
        Message first;
        if (!ReadMessage(*channel, first))
        {
            return;
        }
        channel->SetReadDeadline(0);
        if (first.kind == "HELLO")
        {
            auto shared = std::make_shared<std::unique_ptr<Channel>>(std::move(channel));
            OnMain(m_alive, [this, shared, hello = first.args] { Attach(std::move(*shared), hello); });
        }
        else if (first.kind == "EXEC")
        {
            auto shared = std::make_shared<std::unique_ptr<Channel>>(std::move(channel));
            OnMain(m_alive, [this, shared, first] { OpenRelay(std::move(*shared), first); });
        }
    }

    Message Server::Hello() const
    {
        return Reply("HELLO", 0, "hello",
            PackArgs(Protocol, m_service->Fingerprint(), m_service->ShareFolder(), m_service->RemoteCommands(), m_service->BeingWatched()));
    }

    void Server::Attach(std::unique_ptr<Channel> channel, const Fields& hello)
    {
        if (m_service == nullptr)
        {
            return;
        }
        int protocol = 0;
        std::string wayland;
        std::string x11;
        if (ReadArgs(hello, protocol, wayland, x11) && m_onDisplay && (!wayland.empty() || !x11.empty()))
        {
            m_onDisplay(wayland, x11);
        }
        const int id = m_nextClient++;
        auto client = std::make_shared<Client>();
        client->link = std::make_unique<Link>(
            std::move(channel), [this, id](Message message) { OnMessage(id, std::move(message)); }, [this, id] { Detach(id); });
        client->link->Send(Hello());
        SendPeers(*client, m_service->Peers());
        m_clients[id] = client;
    }

    void Server::Detach(int id)
    {
        const auto found = m_clients.find(id);
        if (found == m_clients.end())
        {
            return;
        }
        const std::shared_ptr<Client> client = found->second;
        m_clients.erase(found);
        if (m_service == nullptr)
        {
            return;
        }
        // What only that desktop knew goes with it: its window, its web terminals, the updates it showed.
        SetWatching();
        if (client->servesWeb)
        {
            m_service->SetLocalWebPort(0);
        }
        for (const std::string& key : client->updates)
        {
            m_service->SetLocalUpdate("", key);
        }
        // Dropped at the main loop's next turn: this runs inside its own link's handler.
        OnMain(std::weak_ptr<int>(m_alive), [client] {});
    }

    void Server::SetWatching()
    {
        bool watching = false;
        for (const auto& [id, client] : m_clients)
        {
            watching = watching || client->watching;
        }
        m_service->SetWatching(watching);
    }

    void Server::SendTo(int id, Message message)
    {
        const auto found = m_clients.find(id);
        if (found != m_clients.end())
        {
            found->second->link->Send(std::move(message));
        }
    }

    void Server::Tell(const std::string& verb, Fields args, std::string body)
    {
        for (const auto& [id, client] : m_clients)
        {
            client->link->Send(Reply("EV", 0, verb, args, body));
        }
    }

    void Server::SendPeers(Client& client, const std::vector<PeerView>& peers)
    {
        client.link->Send(Reply("EV", 0, "peers", PackArgs(peers.size())));
        for (const PeerView& peer : peers)
        {
            client.link->Send(Reply("EV", 0, "peer", Pack(peer)));
        }
    }

    void Server::TellPeers(const std::vector<PeerView>& peers)
    {
        for (const auto& [id, client] : m_clients)
        {
            SendPeers(*client, peers);
        }
    }

    void Server::OnMessage(int id, Message message)
    {
        if (m_service == nullptr || m_clients.count(id) == 0)
        {
            return;
        }
        if (message.kind == "REQ")
        {
            Answer(id, message);
            return;
        }
        std::cerr << "desk: a desktop sent " << SanitizeText(message.kind, MaxNameBytes) << "; dropping it" << std::endl;
        m_clients[id]->link->Close();
    }

    void Server::Answer(int id, const Message& request)
    {
        ShareApi& service = *m_service;
        Client& client = *m_clients[id];
        const Fields& args = request.args;
        const std::string& verb = request.verb;
        const uint64_t ask = request.id;
        std::weak_ptr<int> alive = m_alive;
        // Answers go to that desktop while it is attached.
        auto answer = [this, id, ask, alive](const std::string& kind, const std::string& what, Fields fields, std::string body = {}) {
            if (!alive.expired())
            {
                SendTo(id, Reply(kind.c_str(), ask, what, std::move(fields), std::move(body)));
            }
        };
        auto done = [answer, verb](bool ok, const std::string& error) { answer("RES", verb, PackArgs(ok, error)); };
        std::string fingerprint;
        std::string text;
        bool on = false;
        bool bad = false;

        if (verb == "watching" && ReadArgs(args, on))
        {
            client.watching = on;
            SetWatching();
        }
        else if (uint16_t port = 0; verb == "webport" && ReadArgs(args, port))
        {
            client.servesWeb = port != 0;
            service.SetLocalWebPort(port);
        }
        else if (verb == "remotecommands" && ReadArgs(args, on))
        {
            service.SetRemoteCommands(on);
            Tell("state", PackArgs(service.RemoteCommands(), service.BeingWatched()));
        }
        else if (verb == "sharedcommands")
        {
            FieldReader reader{args, 0};
            std::vector<PeerCommand> commands;
            VisitAll(reader, commands, MaxSharedCommands * 4);
            bad = !reader.ok || reader.at != args.size();
            if (!bad)
            {
                service.SetSharedCommands(std::move(commands));
            }
        }
        else if (float x = 0, z = 0; verb == "island" && ReadArgs(args, fingerprint, x, z))
        {
            service.SetIslandPlace(fingerprint, x, z);
        }
        else if (verb == "islandlock" && ReadArgs(args, fingerprint, on))
        {
            service.SetIslandLocked(fingerprint, on);
        }
        else if (std::string key; verb == "update" && ReadArgs(args, text, key))
        {
            if (text.empty())
            {
                client.updates.erase(key);
            }
            else
            {
                client.updates.insert(key);
            }
            service.SetLocalUpdate(text, key);
        }
        else if (verb == "prism" && ReadArgs(args, text))
        {
            {
                std::lock_guard lock{m_prismMutex};
                m_prismKey = text;
                m_prismMesh = BytesOf(request.body);
            }
            service.SetLocalPrismModel(text);
        }
        else if (verb == "probe" && args.empty())
        {
            service.ProbeHostsNow();
        }
        else if (verb == "forget" && ReadArgs(args, fingerprint))
        {
            service.Forget(fingerprint);
        }
        else if (verb == "block" && ReadArgs(args, fingerprint))
        {
            service.Block(fingerprint);
        }
        else if (verb == "stopjob" && ReadArgs(args, text))
        {
            service.StopLocalJob(text);
        }
        else if (verb == "stopjobkey" && ReadArgs(args, text))
        {
            service.StopLocalJobByKey(text);
        }
        else if (verb == "pair" && ReadArgs(args, fingerprint))
        {
            service.Pair(fingerprint, [answer, verb](const PairProgress& progress) { answer(progress.finished ? "RES" : "PROG", verb, Pack(progress)); });
        }
        else if (verb == "list" && ReadArgs(args, fingerprint, text))
        {
            service.List(fingerprint, text, [answer, verb](RemoteListing listing) { answer("RES", verb, Pack(std::move(listing))); });
        }
        else if (verb == "fetch" && ReadArgs(args, fingerprint, text))
        {
            service.Fetch(fingerprint, text, [answer, verb](bool ok, const std::string& pathOrError) { answer("RES", verb, PackArgs(ok, pathOrError)); });
        }
        else if (verb == "send" || verb == "show")
        {
            FieldReader reader{args, 0};
            reader(fingerprint);
            std::vector<std::string> paths;
            VisitAll(reader, paths, MaxFrameFields);
            bad = !reader.ok || reader.at != args.size();
            if (!bad && verb == "send")
            {
                service.Send(fingerprint, std::move(paths),
                    [answer, verb](const SendProgress& progress) { answer(progress.finished ? "RES" : "PROG", verb, Pack(progress)); });
            }
            else if (!bad)
            {
                service.Show(fingerprint, std::move(paths), done);
            }
        }
        else if (verb == "sendupdate" && ReadArgs(args, fingerprint, text))
        {
            service.SendUpdate(fingerprint, text, done);
        }
        else if (verb == "prismmesh" && ReadArgs(args, fingerprint, text))
        {
            service.FetchPrismMesh(fingerprint, text, [answer, verb](bool ok, std::vector<uint8_t> mesh, const std::string& error) {
                answer("RES", verb, PackArgs(ok, error), BytesOf(mesh));
            });
        }
        else if (verb == "setprism" && ReadArgs(args, fingerprint, text))
        {
            service.SetPeerPrism(fingerprint, text, BytesOf(request.body), done);
        }
        else if (std::string job; verb == "canceljob" && ReadArgs(args, fingerprint, job))
        {
            service.CancelJob(fingerprint, job, done);
        }
        else if (verb == "stopshow" && ReadArgs(args, fingerprint))
        {
            service.StopShow(fingerprint, done);
        }
        else if (verb == "controlshow" && ReadArgs(args, fingerprint, text))
        {
            service.ControlShow(fingerprint, text, done);
        }
        else
        {
            bad = true;
        }
        if (bad)
        {
            std::cerr << "desk: a desktop asked " << SanitizeText(verb, MaxNameBytes) << " in a way this service does not know" << std::endl;
            if (ask != 0)
            {
                answer("RES", verb, PackArgs(false, std::string("This Gibson service does not know that request; update it.")));
            }
        }
    }

    void Server::OpenRelay(std::unique_ptr<Channel> channel, const Message& request)
    {
        auto relay = std::make_shared<Relay>();
        relay->local = std::move(channel);
        std::string fingerprint;
        std::optional<ExecRequest> exec;
        {
            FieldReader reader{request.args, 0};
            reader(fingerprint);
            if (reader.ok)
            {
                exec = Unpack<ExecRequest>(request.args, 1);
            }
        }
        if (m_service == nullptr || !exec)
        {
            WriteMessage(*relay->local, Reply("RES", 0, "exec", PackArgs(std::string(m_service ? "Not a terminal request." : Gone))));
            return;
        }
        {
            std::lock_guard lock{m_relayMutex};
            std::erase_if(m_relays, [](const std::weak_ptr<Relay>& weak) { return weak.expired(); });
            m_relays.push_back(relay);
        }
        m_service->OpenExec(fingerprint, *exec, [this, relay, alive = std::weak_ptr<int>(m_alive)](std::shared_ptr<ExecStream> stream, const std::string& error) {
            if (alive.expired() || !stream)
            {
                WriteMessage(*relay->local, Reply("RES", 0, "exec", PackArgs(alive.expired() ? std::string(Gone) : error)));
                relay->local->Close();
                return;
            }
            relay->stream = std::move(stream);
            if (!WriteMessage(*relay->local, Reply("RES", 0, "exec", PackArgs(std::string()))))
            {
                relay->stream->Write({ExecInput::Kind::Hangup, {}, {}});
                relay->stream->Close();
                return;
            }
            // What the desktop types goes there; when the desktop goes, the command hangs up.
            m_pool.Spawn([relay] {
                ExecInput input;
                while (ReadExecInput(*relay->local, input))
                {
                    if (!relay->stream->Write(input))
                    {
                        break;
                    }
                }
                relay->stream->Write({ExecInput::Kind::Hangup, {}, {}});
                relay->stream->Close();
                relay->local->Close();
            });
            // What it writes comes back, to its exit.
            m_pool.Spawn([relay] {
                ExecOutput output;
                while (relay->stream->Read(output))
                {
                    if (!WriteExecOutput(*relay->local, output) || output.kind == ExecOutput::Kind::Exit)
                    {
                        break;
                    }
                }
                relay->local->Close();
            });
        });
    }
}
