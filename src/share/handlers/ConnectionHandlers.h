#pragma once

// The ways a connection can begin: HELLO, CONTROL, and bulk requests.

#include "BulkServer.h"
#include "ConnectionRouter.h"
#include "LinkManager.h"

namespace Gibson
{
    // HELLO: answers with this computer's name and the account Gibson runs as, which is what
    // another computer logs in as to reach it.
    class HelloHandler : public ConnectionHandler
    {
    public:
        HelloHandler(const std::string& selfName, std::string selfUser)
            : m_selfName{selfName}
            , m_selfUser{std::move(selfUser)}
        {
        }
        std::string_view Verb() const override { return "HELLO"; }
        void Handle(ConnectionSession& session, Fields first) override;

    private:
        const std::string& m_selfName;
        std::string m_selfUser;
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
