#pragma once

// `gibson-attach --stdio [socket]`: the bridge sshd starts when another computer
// logs in to reach this one's Gibson. It joins its own standard input and output
// to the private socket of the Gibson that runs as this user, after one frame
// that says where the login came from. ssh has already decided who may log in;
// the socket only opens for this user.

namespace Gibson
{
    // Returns the exit status.
    int RunStdioBridge(const char* socketPath);
}
