#pragma once

// UPDATE <size>: a new version of Gibson (a source archive) from a paired
// computer. It is only stored; whether it is built is up to the user here.

#include "BulkRouter.h"

namespace Gibson
{
    class UpdateHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "UPDATE"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };
}
