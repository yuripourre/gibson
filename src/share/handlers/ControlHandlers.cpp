#include "handlers/ControlHandlers.h"

namespace Gibson
{
    void SubscribeHandler::Handle(ControlSession& session, const Fields&)
    {
        session.services.links.Subscribe(session.peer);
        if (const auto stats = session.services.stats.SharedFrame())
        {
            session.link.Enqueue(*stats);
        }
        StatsExchange& stats = session.services.stats;
        session.Post([&stats] { stats.CheckWatched(); });
    }

    void UnsubscribeHandler::Handle(ControlSession& session, const Fields&)
    {
        session.services.links.Unsubscribe(session.peer);
        StatsExchange& stats = session.services.stats;
        session.Post([&stats] { stats.CheckWatched(); });
    }

    void StatsHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (auto stats = ParseStats(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, stats = std::move(*stats)] {
                if (services.events.stats)
                {
                    services.events.stats(peer, stats);
                }
            });
        }
    }

    void GenerationHandler::Handle(ControlSession& session, const Fields&)
    {
        ControlServices& services = session.services;
        session.Post([&services, peer = session.peer] {
            if (services.events.shareChanged)
            {
                services.events.shareChanged(peer);
            }
        });
    }

    void GoodbyeHandler::Handle(ControlSession& session, const Fields& frame)
    {
        const bool asleep = frame.size() > 1 && frame[1] == "asleep";
        ControlServices& services = session.services;
        services.sends.Cancel(session.peer);
        session.Post([&services, peer = session.peer, asleep] {
            if (services.events.goodbye)
            {
                services.events.goodbye(peer, asleep);
            }
        });
    }
}
