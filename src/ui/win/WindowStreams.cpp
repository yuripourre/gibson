// Windows has no Mutter screen cast. App buildings still appear from the process list.

#include "WindowStreams.h"

namespace Gibson
{
    WindowStreams::WindowStreams(FrameHandler, EndedHandler)
    {
    }

    WindowStreams::~WindowStreams() = default;

    void WindowStreams::SetWanted(const std::vector<uint64_t>&)
    {
    }
}
