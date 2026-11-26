#include "handlers/ControlHandlers.h"

#include "Generation.h"

namespace Gibson
{
    void SubscribeHandler::Handle(ControlSession& session, const Fields&)
    {
        session.services.links.Subscribe(session.peer);
        if (const auto stats = session.services.stats.SharedFrame())
        {
            session.link.Enqueue(*stats);
        }
        if (const auto job = session.services.stats.SharedGenFrame())
        {
            session.link.Enqueue(*job);
        }
        if (const auto workers = session.services.stats.SharedWorkersFrame())
        {
            session.link.Enqueue(*workers);
        }
        if (const auto names = session.services.stats.SharedPortNamesFrame())
        {
            session.link.Enqueue(*names);
        }
        if (const auto web = session.services.stats.SharedWebPortFrame())
        {
            session.link.Enqueue(*web);
        }
        if (const auto show = session.services.stats.SharedShowFrame())
        {
            session.link.Enqueue(*show);
        }
        if (const auto heat = session.services.stats.SharedCpuTempFrame())
        {
            session.link.Enqueue(*heat);
        }
        if (const auto links = session.services.stats.SharedNetLinksFrame())
        {
            session.link.Enqueue(*links);
        }
        session.link.Enqueue(session.services.stats.SharedPrismModelFrame());
        ControlServices& services = session.services;
        session.Post([&services, peer = session.peer] {
            services.stats.CheckWatched();
            if (services.events.subscribed)
            {
                services.events.subscribed(peer);
            }
        });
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

    void GenJobHandler::Handle(ControlSession& session, const Fields& frame)
    {
        std::vector<PeerGenJob> others;
        if (auto job = ParseGenJob(frame, &others))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, job = std::move(*job), others = std::move(others)] {
                if (services.events.genJob)
                {
                    services.events.genJob(peer, job, others);
                }
            });
        }
    }

    void WorkersHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (auto workers = ParseGenWorkers(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, workers = std::move(*workers)] {
                if (services.events.workers)
                {
                    services.events.workers(peer, workers);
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

    void ShowFlagHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (const auto on = ParseShow(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, on = *on] {
                if (services.events.show)
                {
                    services.events.show(peer, on);
                }
            });
        }
    }

    void WebPortHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (const auto port = ParseWebPort(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, port = *port] {
                if (services.events.webPort)
                {
                    services.events.webPort(peer, port);
                }
            });
        }
    }

    void CpuTempHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (const auto celsius = ParseCpuTemp(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, celsius = *celsius] {
                if (services.events.cpuTemp)
                {
                    services.events.cpuTemp(peer, celsius);
                }
            });
        }
    }

    void NetLinksHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (auto links = ParseNetLinks(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, links = std::move(*links)] {
                if (services.events.netLinks)
                {
                    services.events.netLinks(peer, links);
                }
            });
        }
    }

    void PrismModelHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (auto key = ParsePrismModel(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, key = std::move(*key)] {
                if (services.events.prismModel)
                {
                    services.events.prismModel(peer, key);
                }
            });
        }
    }

    void PortNamesHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (auto names = ParsePortNames(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, names = std::move(*names)] {
                if (services.events.portNames)
                {
                    services.events.portNames(peer, names);
                }
            });
        }
    }
}
