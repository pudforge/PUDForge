#pragma once
// The copies of unsaved maps (pfe::writeRecovery) as the program keeps them: written every half minute for each open map
// that changed since, gone when the map is saved or closed.

namespace pfapp {

struct Document;

// Asks about the copies the last run left, then starts to keep this run's. Once, when the window is up.
void startRecovery();
// The copies as they should be now (each half minute; a snapshot with PUDFORGE_RECOVERY, a folder of its own, asks for it).
void keepRecovery();
// The map is saved, or closed with its changes dropped: its copy goes.
void forgetRecovery(Document& d);

}  // namespace pfapp
