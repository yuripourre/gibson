#pragma once

// SHOW <count>, then one frame <name> <size> and that many bytes per file:
// a picture or a video a paired computer dropped on this one's screen. It is
// opened fullscreen. SHOWSTOP ends the showing that same computer started.
// SHOWCTL <pause|next|previous|forward|back|subtitles> drives the one that is up.

#include "BulkRouter.h"

namespace Gibson
{
    class ShowHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "SHOW"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class ShowStopHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "SHOWSTOP"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class ShowControlHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "SHOWCTL"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };
}
