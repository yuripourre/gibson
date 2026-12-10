#pragma once

// LLM: a request for this computer's language model server (LlmServe.h), answered with
// the server's raw HTTP response; and LLMMODELS, the models it has.

#include "BulkRouter.h"
#include "ControlRouter.h"

namespace Gibson
{
    // LLM <method> <path> <body bytes>, answered OK or ERR <why>; after OK the caller sends the body,
    // and gets the response as OUT chunks, then EXIT 0 (it ended), 1 (it broke), 2 (nothing came).
    class LlmHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "LLM"; }
        size_t FieldCount() const override { return 4; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // The other computer's models (LLMMODELS).
    class LlmModelsHandler : public ControlHandler
    {
    public:
        std::string_view Verb() const override { return "LLMMODELS"; }
        void Handle(ControlSession& session, const Fields& frame) override;
    };
}
