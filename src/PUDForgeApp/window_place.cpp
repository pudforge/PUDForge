// The main window's place across starts. A maximized window's own size is the screen's, so the place that is kept is
// the last one the window had while it was not maximized (an event watch follows it); a window from a screen that is
// gone opens on the main screen.

#include "window_place.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "app.h"

namespace pfapp {

namespace {

SDL_WindowID gWatched = 0;
SDL_Rect gNormal{};  // the last place and size (points) while not maximized, minimized or full screen

void noteNormal(SDL_Window* w) {
    if (!w || (SDL_GetWindowFlags(w) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN))) return;
    SDL_Rect r{};
    SDL_GetWindowPosition(w, &r.x, &r.y);
    SDL_GetWindowSize(w, &r.w, &r.h);
    if (r.w > 0 && r.h > 0) gNormal = r;
}

bool SDLCALL watch(void*, SDL_Event* e) {
    if ((e->type == SDL_EVENT_WINDOW_MOVED || e->type == SDL_EVENT_WINDOW_RESIZED) && e->window.windowID == gWatched)
        noteNormal(SDL_GetWindowFromID(gWatched));
    return true;
}

// The work area of the screen that has most of `r` (none: 0).
SDL_DisplayID displayOf(const SDL_Rect& r) {
    int n = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&n);
    SDL_DisplayID best = 0;
    long long bestArea = 0;
    for (int i = 0; i < n; ++i) {
        SDL_Rect area{}, cut{};
        if (SDL_GetDisplayUsableBounds(ids[i], &area) && SDL_GetRectIntersection(&r, &area, &cut) && (long long)cut.w * cut.h > bestArea)
            best = ids[i], bestArea = (long long)cut.w * cut.h;
    }
    SDL_free(ids);
    return best;
}

}  // namespace

void placeWindow(SDL_Window* w) {
    if (!w) return;
    App& a = app();
    SDL_Rect r{a.number("Window/X", 0), a.number("Window/Y", 0), a.number("Window/Width", 0), a.number("Window/Height", 0)};
    // A third of it on a screen is enough to find it and drag it back; less is a screen that is gone.
    if (r.w >= 200 && r.h >= 150) {
        if (const SDL_DisplayID d = displayOf(r)) {
            SDL_Rect area{}, cut{};
            SDL_GetDisplayUsableBounds(d, &area);
            SDL_GetRectIntersection(&r, &area, &cut);
            if ((long long)cut.w * cut.h * 3 >= (long long)r.w * r.h) {
                r.w = std::min(r.w, area.w), r.h = std::min(r.h, area.h);
                SDL_SetWindowSize(w, r.w, r.h);
                SDL_SetWindowPosition(w, r.x, std::max(r.y, area.y));  // (the title bar stays reachable)
                return;
            }
        }
    }
    SDL_Rect area{};
    if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area)) return;
    const int ww = std::min(1600, area.w * 9 / 10), wh = std::min(1000, area.h * 9 / 10);
    SDL_SetWindowSize(w, ww, wh);
    SDL_SetWindowPosition(w, area.x + (area.w - ww) / 2, area.y + (area.h - wh) / 2);
}

void windowShown(SDL_Window* w) {
    if (!w) return;
    noteNormal(w);
    gWatched = SDL_GetWindowID(w);
    SDL_AddEventWatch(watch, nullptr);
    if (app().number("Window/Maximized", 0)) SDL_MaximizeWindow(w);
}

void saveWindowPlace(SDL_Window* w) {
    if (!w) return;
    noteNormal(w);
    App& a = app();
    if (gNormal.w > 0 && gNormal.h > 0) {
        a.setNumber("Window/X", gNormal.x), a.setNumber("Window/Y", gNormal.y);
        a.setNumber("Window/Width", gNormal.w), a.setNumber("Window/Height", gNormal.h);
    }
    a.setNumber("Window/Maximized", (SDL_GetWindowFlags(w) & SDL_WINDOW_MAXIMIZED) != 0);
    SDL_RemoveEventWatch(watch, nullptr);
}

}  // namespace pfapp
