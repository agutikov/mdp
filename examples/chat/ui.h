// The two ways the chat client talks to the person at the terminal (boilerplate, both over a session): plain lines, and a
// screen drawn with FTXUI.
#pragma once

#include "session.h"

#include <string>

namespace chat {

// Reads lines from standard input, writes the session's lines to standard output; the end of the input leaves the room.
// Returns the exit status.
int run_plain(session& session);

// Draws the room on the whole terminal; Ctrl-C leaves it. `server` is shown in the title. Returns the exit status.
int run_screen(session& session, const std::string& server);

} // namespace chat
