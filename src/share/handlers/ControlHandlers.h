#pragma once

// The verbs of a control link: SUBSCRIBE, UNSUBSCRIBE, STATS, GENJOB, WORKERS, GENERATION, SHOW, GOODBYE.

#include "ControlRouter.h"

namespace Gibson
{
    // The other computer wants our stats while its window shows.
    class SubscribeHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "SUBSCRIBE"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    class UnsubscribeHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "UNSUBSCRIBE"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The other computer's numbers.
    class StatsHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "STATS"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The generation job running on the other computer (GENJOB), or none.
    class GenJobHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "GENJOB"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The other computer's generation workers (WORKERS).
    class WorkersHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "WORKERS"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // Who listens on the other computer's ports (PORTNAMES).
    class PortNamesHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "PORTNAMES"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // Whether the other computer will open a picture or a video fullscreen (SHOW 0|1).
    class ShowFlagHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "SHOW"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // Where the other computer serves its browser terminals (WEBPORT).
    class WebPortHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "WEBPORT"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // How hot the other computer's CPU is (CPUTEMP).
    class CpuTempHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "CPUTEMP"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The other computer's network interfaces (NETLINKS).
    class NetLinksHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "NETLINKS"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The model on the other computer's CPU prism (PRISMMODEL).
    class PrismModelHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "PRISMMODEL"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The other computer's shared folder changed.
    class GenerationHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "GENERATION"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };

    // The other computer is going away, asleep or for good.
    class GoodbyeHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "GOODBYE"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };
}
