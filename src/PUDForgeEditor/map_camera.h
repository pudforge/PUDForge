#pragma once
// Where the map view looks: StarDraft's camera (its docs/spec/map-view.md, VIEW-20 to VIEW-29), on Warcraft II's
// square grid. Window-free, so the zoom at the mouse, the clamp and the glides are tested (src/Tests/test_camera.cpp);
// the map view only feeds it the input and draws what it says.
//
// The zoom is continuous, 1/16 to 16 times; zoom 1 is the game's 32 pixels a tile (times the display's scale). A tile
// is still drawn a whole number of device pixels (the artwork is pixel art: at 1.2 times a tile would be 38.4 px and
// every edge would soften), so every point the camera turns into a tile, and back, goes through tilePx(). The map
// point under the mouse then stays under it exactly, whatever the rounding did to the tile's size.
//
// The camera's place is the map point (in tiles, with the fraction) at the view's top left corner. It may be outside
// the map: the view goes up to half a view past each edge, and a map smaller than the view keeps its middle in the view.

namespace pfe {

class MapCamera {
public:
    static constexpr double kMinZoom = 1.0 / 16, kMaxZoom = 16;
    static constexpr double kFitMost = 4;           // a fit never enlarges past this (a 32 x 32 map is not a wall)
    static constexpr double kNotch = 1.2;           // a wheel's notch (VIEW-21)
    static constexpr double kKeyIn = 1.25, kKeyOut = 0.8;  // Zoom in and Zoom out (VIEW-22)
    static constexpr double kArrowPx = 64;          // an arrow key's scroll, in screen pixels at scale 1 (VIEW-28)
    static constexpr double kGlideSeconds = 0.22;   // a jump to a place (VIEW-27)
    static constexpr double kZoomGlideTau = 0.04;   // the smooth zoom's time constant: there in about a tenth (VIEW-24)
    static constexpr double kPanDead = 8, kPanSpeed = 6;  // Pan map: the still zone and the speed (VIEW-13)

    // --- what the camera looks at and through
    void setMap(int w, int h);
    void setViewport(int w, int h, double dpr);
    // More ground the view may go to (Resize Map's frame past the map's edge): in tiles.
    void setExtraBox(double x0, double y0, double x1, double y1);
    void clearExtraBox() { box_ = false; }
    int mapW() const { return mapW_; }
    int mapH() const { return mapH_; }
    int viewW() const { return viewW_; }
    int viewH() const { return viewH_; }
    double dpr() const { return dpr_; }

    // --- where it is
    double zoom() const { return zoom_; }
    double x() const { return x_; }
    double y() const { return y_; }
    int zoomPercent() const;
    // Device pixels a tile: 32 times the zoom times the scale, rounded, at least 1.
    int tilePx() const { return tilePxAt(zoom_); }
    int tilePxAt(double zoom) const;
    // The map point (tiles, with the fraction) under a point of the view, and the tile and grid corner there.
    void mapPoint(double px, double py, double& fx, double& fy) const;
    bool tileAt(double px, double py, int& tx, int& ty) const;
    bool cornerAt(double px, double py, int& cx, int& cy) const;
    // The tiles on screen, clipped to the map (what to draw).
    void region(int& x0, int& y0, int& cols, int& rows) const;
    // Where tile (0, 0)'s top left corner is in the view, in whole pixels.
    void origin(int& ox, int& oy) const;
    // The map point in the middle of the view.
    double centreX() const;
    double centreY() const;
    // A fit is a statement about the window: a host that resizes the view fits again while this holds.
    bool fitted() const { return fitted_; }

    // --- moves at once (each stops a glide and clamps)
    void setZoom(double zoom);                       // around the top left corner
    void setScroll(double x, double y);
    void setView(double zoom, double cx, double cy); // the zoom, and the map point in the middle of the view
    void centreOn(double cx, double cy) { setView(zoom_, cx, cy); }
    // Keeps the view inside its box (VIEW-20). Every move calls it; a host that moved the camera by hand may too.
    void clamp();
    // The zoom changes `factor` times around the view point (px, py): the map point under it stays (VIEW-21).
    void zoomAt(double factor, double px, double py);
    // The map moves (dx, dy) screen pixels with the fingers or the mouse: the content follows.
    void panBy(double dx, double dy);
    // The zoom that shows the whole map, at most kFitMost (VIEW-25); 0 with no viewport yet.
    double fitZoom() const;
    // The whole map, its middle in the view's middle. False when the view has no size yet (the host fits later).
    bool fit();
    // The zoom and the middle that fit a tile rectangle with a tile's margin round it; false: nothing to fit.
    bool fitRectView(int x, int y, int w, int h, double& zoom, double& cx, double& cy) const;
    bool fitRect(int x, int y, int w, int h);
    // Pan map (the middle button held): the camera moves toward the mouse, (dx, dy) screen pixels from where the button
    // went down; `dt` the seconds since the last step. True: it moved.
    bool middlePan(double dx, double dy, double dt);
    // macOS's smart zoom at (px, py): two times in; the next one, while the zoom is still that, back (VIEW-23).
    void smartZoom(double px, double py);

    // --- the glides (VIEW-24, VIEW-27). Off (smoothZoom, smoothPan false: the settings, a snapshot, a test), a glide
    // is at its goal at once.
    bool smoothZoom = true, smoothPan = true;
    // A wheel's notch or a zoom key: the goal moves `factor` times on from where the last glide was going, around
    // (px, py). `most`: the largest zoom it may reach.
    void zoomGlide(double factor, double px, double py, double most = kMaxZoom);
    // A jump to a place: the zoom and the middle glide there in about a fifth of a second.
    void glideTo(double zoom, double cx, double cy);
    // A frame's step (`dt`: the seconds since the last one). True while the view moves. Another move of the camera
    // since the last step (a pan, the wheel, a hand-set scroll) stops a glide.
    bool step(double dt);
    void stopGlides() { zoomGlide_.on = viewGlide_.on = false; }
    bool gliding() const { return zoomGlide_.on || viewGlide_.on; }
    // Where the zoom is going (the zoom itself when nothing glides).
    double zoomGoal() const;

private:
    void box(double& lx, double& ly, double& hx, double& hy) const;
    void noteStep();
    bool movedSinceStep() const;

    int mapW_ = 0, mapH_ = 0, viewW_ = 0, viewH_ = 0;
    double dpr_ = 1;
    double zoom_ = 1, x_ = 0, y_ = 0;
    bool fitted_ = false;
    bool box_ = false;
    double bx0_ = 0, by0_ = 0, bx1_ = 0, by1_ = 0;
    // The view after the last glide's step: another place means something else moved it.
    double zoomWas_ = 0, xWas_ = 0, yWas_ = 0;
    struct ZoomGlide {
        bool on = false, fresh = false;
        double goal = 1, px = 0, py = 0;
    } zoomGlide_;
    struct ViewGlide {
        bool on = false, fresh = false;
        double zoom0 = 1, cx0 = 0, cy0 = 0, zoom1 = 1, cx1 = 0, cy1 = 0, t = 0;
    } viewGlide_;
    double smartBefore_ = 0, smartAfter_ = 0;
};

}  // namespace pfe
