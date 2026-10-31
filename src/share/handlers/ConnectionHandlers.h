#pragma once

// The ways a connection can begin: HELLO, PAIR, CONTROL, and bulk requests.

#include "BulkServer.h"
#include "ConnectionRouter.h"
#include "LinkManager.h"
#include "Pairing.h"

namespace Gibson
{
    // HELLO: answers with this computer's name; anyone may ask.
    class HelloHandler : public ConnectionHandler
    {
    public:
        explicit HelloHandler(const std::string& selfName)
            : m_selfName{selfName}
        {
        }
        std::string_view Verb() const override { return "HELLO"; }
        bool NeedsPairing() const override { return false; }
        void Handle(ConnectionSession& session, Fields first) override;

    private:
        const std::string& m_selfName;
    };

    // PAIR <name>: a stranger asks to pair.
    class PairHandler : public ConnectionHandler
    {
    public:
        explicit PairHandler(Pairing& pairing)
            : m_pairing{pairing}
        {
        }
        std::string_view Verb() const override { return "PAIR"; }
        bool NeedsPairing() const override { return false; }
        void Handle(ConnectionSession& session, Fields first) override;

    private:
        Pairing& m_pairing;
    };

    // CONTROL: opens the long-lived link.
    class ControlLinkHandler : public ConnectionHandler
    {
    public:
        explicit ControlLinkHandler(LinkManager& links)
            : m_links{links}
        {
        }
        std::string_view Verb() const override { return "CONTROL"; }
        void Handle(ConnectionSession& session, Fields first) override;

    private:
        LinkManager& m_links;
    };

    // Anything else is a bulk request.
    class BulkConnectionHandler : public ConnectionHandler
    {
    public:
        explicit BulkConnectionHandler(BulkServer& server)
            : m_server{server}
        {
        }
        std::string_view Verb() const override { return ""; }
        void Handle(ConnectionSession& session, Fields first) override;

    private:
        BulkServer& m_server;
    };
}
