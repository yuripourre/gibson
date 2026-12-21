#pragma once

// The browser terminals from a terminal, with no window of Gibson's:
//
//   gibson-desktop --web-qr                  the address, the PIN and the sign-in QR code, drawn in the terminal
//   gibson-desktop --web-qr=FILE.png         the code as a picture (the top bar shows it this way)
//   ... --web-qr-host=ADDRESS                the same code with that address of this computer's (a Tailscale one, say)
//   gibson-desktop --web-terminals=on|off    turn them on or off: in the running desktop at once, else from its next start
//
// The code comes from the file the desktop keeps while they are on (WebSignIn.h).

#include <string>

namespace Gibson
{
    // 0, or 1 with the reason on stderr.
    int WebQrCommand(const std::string& png, const std::string& host);
    int WebTerminalsCommand(const std::string& state);
}
