#include "ControlRouter.h"

namespace Gibson
{
    void ControlRouter::Add(std::unique_ptr<ControlHandler> handler)
    {
        m_handlers.push_back(std::move(handler));
    }

    ControlHandler* ControlRouter::Find(std::string_view verb) const
    {
        for (const auto& handler : m_handlers)
        {
            if (handler->Verb() == verb)
            {
                return handler.get();
            }
        }
        return nullptr;
    }

    void ControlRouter::Dispatch(ControlSession& session, const Fields& frame) const
    {
        if (frame.empty())
        {
            return;
        }
        if (ControlHandler* handler = Find(frame[0]))
        {
            handler->Handle(session, frame);
        }
    }
}
