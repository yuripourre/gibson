#pragma once

// The frames paired computers send over their long-lived control link:
// subscriptions, stats, share changes, goodbyes. Each verb is a
// ControlHandler; a verb nobody handles is ignored.

#include "ControlLink.h"
#include "LinkRegistry.h"
#include "Peer.h"
#include "SendQueues.h"
#include "StatsExchange.h"
#include "WorkerPool.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // What a computer on the other end of a link did, as the main thread hears it.
    struct PeerEvents
    {
        // The link is up; `address` is where its connection comes from.
        // `name` and `user` are what the other computer said of itself when it connected (may be empty).
        std::function<void(const std::string& fingerprint, const std::string& address, const std::string& name, const std::string& user)> linkUp;
        std::function<void(const std::string& fingerprint)> linkDown;
        std::function<void(const std::string& fingerprint)> shareChanged;
        std::function<void(const std::string& fingerprint, const PeerStats& stats)> stats;
        // Its generation jobs: the one that has run longest (or none), and those beside it.
        std::function<void(const std::string& fingerprint, const PeerGenJob& job, const std::vector<PeerGenJob>& others)> genJob;
        std::function<void(const std::string& fingerprint, const std::vector<PeerWorker>& workers)> workers;
        // Who listens on its ports.
        std::function<void(const std::string& fingerprint, const std::vector<PeerPortName>& names)> portNames;
        // Where it serves its browser terminals (0: nowhere).
        std::function<void(const std::string& fingerprint, uint16_t port)> webPort;
        // It will open a picture or a video fullscreen (SHOW).
        std::function<void(const std::string& fingerprint, bool on)> show;
        // How hot its CPU is (°C; 0: it cannot tell).
        std::function<void(const std::string& fingerprint, int celsius)> cpuTemp;
        // Its network interfaces.
        std::function<void(const std::string& fingerprint, const std::vector<PeerLink>& links)> netLinks;
        // The key of the model on its CPU prism (empty: a plain one).
        std::function<void(const std::string& fingerprint, const std::string& key)> prismModel;
        // The language models it serves (empty: none).
        std::function<void(const std::string& fingerprint, const std::vector<std::string>& models)> llmModels;
        // It asked for our stats (its window shows).
        std::function<void(const std::string& fingerprint)> subscribed;
        std::function<void(const std::string& fingerprint, bool asleep)> goodbye;
    };

    // What handlers may reach on this machine.
    struct ControlServices
    {
        WorkerPool& pool;
        LinkRegistry& links;
        StatsExchange& stats;
        SendQueues& sends;
        PeerEvents events;
    };

    // One link, from one paired computer.
    struct ControlSession
    {
        ControlServices& services;
        const std::string& peer;
        ControlLink& link;

        // Runs `work` on the main thread.
        void Post(std::function<void()> work) const { services.pool.Post(std::move(work)); }
    };

    class ControlHandler
    {
    public:
        virtual ~ControlHandler() = default;
        virtual std::string_view Verb() const = 0;
        // Runs on the link's reader thread.
        virtual void Handle(ControlSession& session, const Fields& frame) = 0;
    };

    class ControlRouter
    {
    public:
        void Add(std::unique_ptr<ControlHandler> handler);
        ControlHandler* Find(std::string_view verb) const;
        void Dispatch(ControlSession& session, const Fields& frame) const;

    private:
        std::vector<std::unique_ptr<ControlHandler>> m_handlers;
    };
}
