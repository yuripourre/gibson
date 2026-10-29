#include "Arrival.h"

namespace Gibson
{
    CameraPose ArrivalStart(const CameraPose& home, Arrival arrival)
    {
        CameraPose start = home;
        start.radius *= arrival == Arrival::Start ? 1.25f : arrival == Arrival::Enter ? 0.6f : 1.45f;
        return start;
    }

    float ArrivalSeconds(Arrival arrival)
    {
        return arrival == Arrival::Start ? 0.9f : 0.42f;
    }
}
