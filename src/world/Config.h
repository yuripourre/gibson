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
        std::string models;

        static Config Load();
        // Where things go when gibson.conf does not say: the desktop folder, the
        // config folder, the first terminal installed.
        static Config Defaults();
        // gibson.conf's text applied over `defaults`; "~" expands to `home`, and a
        // root that is not a folder is ignored.
        static Config Parse(const std::string& data, Config defaults, const std::string& home);
    };
}
