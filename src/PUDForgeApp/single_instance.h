#pragma once
// One PUDForge for all maps (StarDraft's SHL-126, apps/common/instance.h): the first program listens; a program that
// starts later gives its maps to it and ends. Windows: a named pipe, with a system mutex so programs that start at the
// same moment (Explorer starts one for each of several selected maps) take turns. Linux and the BSDs: a socket file in
// the runtime folder, with a lock file. macOS needs none: the system starts the program once and gives it the files.

#include <functional>
#include <string>
#include <vector>

namespace pfapp {

enum class InstanceStart {
    Sent,       // another program listens: the files went to it (this program ends)
    Listening,  // this program is the first: the files later programs send come to `got`, on the main thread
    Neither,    // no channel (macOS, or the pipe or the socket cannot be made): this program goes on alone
};

// `files`: the maps this program was started with; none: it does not send (it is a program of its own), and listens
// when no other does. The files are made absolute here (the open program has another working folder).
// `got` runs on the main thread, after the event that is running (App::later).
InstanceStart sendOrListen(const std::vector<std::string>& files, std::function<void(std::vector<std::string>)> got);

// Brings the main window to the front (restored when it is minimized): a second start's files opened in it.
void raiseMainWindow();

}  // namespace pfapp
