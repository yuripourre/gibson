#pragma once

// EXEC: runs a command on this computer for a paired one, in a terminal
// (a pty) whose bytes go both ways over the connection.

#include "BulkRouter.h"

#include <atomic>

namespace Gibson
{
    constexpr int MaxRemoteSessions = 8;

    // CMDS: the commands this computer shares, to run on it.
    class CommandsHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "CMDS"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class ExecHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "EXEC"; }
        size_t FieldCount() const override { return 6; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        std::atomic<int> m_running{0};
    };

    // EXECPIPE: a command on pipes, no terminal (ExecRequest::pipes); served as EXEC is.
    class ExecPipeHandler : public ExecHandler
    {
    public:
        std::string_view Verb() const override { return "EXECPIPE"; }
        size_t FieldCount() const override { return 4; }
    };
}
