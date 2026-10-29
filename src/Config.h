#pragma once

#include <string>

namespace Gibson
{
    // Read from ~/.config/gibson/gibson.conf:
    //
    //   [gibson]
    //   root=/home/me/Desktop
    //   show-hidden=false
    //   max-items=2000
    struct Config
    {
        std::string root;
        bool showHidden{false};
        int maxItems{2000};

        static Config Load();
    };
}
