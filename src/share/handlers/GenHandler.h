#pragma once

// GENCAPS and GEN: what the worker here can make, and a job run by it for a
// paired computer, in a job folder of its own that is gone afterwards.

#include "BulkRouter.h"

#include <atomic>

namespace Gibson
{
    // How long `<gen-command> caps` may take.
    constexpr int GenCapsTimeoutSeconds = 60;

    class GenCapsHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENCAPS"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GEN"; }
        size_t FieldCount() const override { return 4; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        // One job at a time on this computer.
        std::atomic<bool> m_busy{false};
    };
}
