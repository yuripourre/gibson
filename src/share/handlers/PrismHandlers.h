#pragma once

#include "BulkRouter.h"

#include <cstddef>
#include <string_view>

namespace Gibson
{
    // PRISMMESH <key>: the mesh of the model on this computer's CPU prism, as
    // OK <size> and its bytes; only the one it shows (PRISMMODEL), so nothing
    // else stored here can be asked for.
    class PrismMeshHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "PRISMMESH"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // SETPRISM <key> <size>, then the mesh's bytes once answered OK: the model
    // for this computer's CPU prism, from a paired computer; SETPRISM alone (the
    // one-field request) goes back to a plain prism. Gated by remote commands.
    class SetPrismHandler : public BulkHandler
    {
    public:
        explicit SetPrismHandler(size_t fields)
            : m_fields{fields}
        {
        }
        std::string_view Verb() const override { return "SETPRISM"; }
        size_t FieldCount() const override { return m_fields; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        size_t m_fields;
    };
}
