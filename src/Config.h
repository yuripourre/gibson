#pragma once

#include <string>

namespace Gibson
{
    // Read from ~/.config/gibson/gibson.conf:
    //
    //   [gibson]
    //   root=/home/me/Desktop      seeds the world on first run
    //   show-hidden=false
    //   max-items=2000
    //   telemetry=true             the live sky, obelisk, river and wall
    //   terminal=ptyxis --         what runs command objects
    //   world=~/.config/gibson/world.ini
    struct Config
    {
        std::string root;
        bool showHidden{false};
        int maxItems{2000};
        bool telemetry{true};
        std::string terminal;
        std::string world;

        static Config Load();
    };
}
