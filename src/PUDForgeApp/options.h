#pragma once
// Tools > Options (options_dialog.cpp) and its start option: the maps that were open when PUDForge closed open again
// (StarDraft's SHL-85, "Open last session's tabs on start").

namespace pfapp {

bool sessionReopenOn();
void setSessionReopenOn(bool on);
// At quit, after every map was saved or let go: the paths of the open maps (a map never saved has none).
void saveSession();
// At start, when no map was given: opens the last session's maps that are still there; true when one opened.
bool reopenSession();

}  // namespace pfapp
