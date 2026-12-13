#pragma once
// The main window's size, place and maximized state, kept in the settings across starts (StarDraft's UX-36, RND-46).

struct SDL_Window;

namespace pfapp {

// Before the window shows: where it was last time, if that is still on a screen; else 1600 x 1000 points (at most
// 90 % of the work area) in the middle of the main screen.
void placeWindow(SDL_Window* w);
// After it shows: maximized again if it was, and its place followed from now on.
void windowShown(SDL_Window* w);
// At the quit: its last place that was not maximized, and whether it is maximized.
void saveWindowPlace(SDL_Window* w);

}  // namespace pfapp
