#pragma once

#include "Camera.h"

namespace Gibson
{
    // How a folder (or the world) comes onto the screen.
    enum class Arrival
    {
        // The first time, at startup.
        Start,
        // Flying into a folder.
        Enter,
        // Flying back out.
        Up,
        // The same place, updated: no flight.
        Refresh,
    };

    // Where the camera starts before flying `home`: further out at startup
    // and coming back out, closer in when entering.
    CameraPose ArrivalStart(const CameraPose& home, Arrival arrival);
    // How long that flight takes (s).
    float ArrivalSeconds(Arrival arrival);
}
