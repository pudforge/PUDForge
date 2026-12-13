#pragma once
// Progress pills (StarDraft's SHL-122 and UX-44): long work (the Remastered import, an export, a long check) shows a
// pill at the top middle of the map with what it does, how far it is, and Stop when it can be stopped. Several pills
// stack. The work itself runs elsewhere (a thread, a timer); the pill only shows it and passes the Stop on.

#include <functional>
#include <string>

namespace pfapp {

// A pill for work: `stop` is called by its Stop button (null: no Stop). The id ends it.
int beginWork(const std::wstring& text, std::function<void()> stop = {});
// How far (`total` 0: busy, no fraction); `text` empty keeps the text.
void workProgress(int id, int done, int total, const std::wstring& text = {});
void endWork(int id);
// The map view laid out (floating_card.cpp's floatingCardsPlace): the pills keep the top middle.
void workPillsPlace();

}  // namespace pfapp
