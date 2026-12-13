#pragma once
// The map: the core composes it in chunks of tiles, the canvas draws the chunks as bitmaps and the editing marks over
// them. Pan, zoom and the hovered tile go through the core's pf_view, so the zoom ladder and the pixel rounding are
// the same as every other client's.

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <vector>

#include "app.h"
#include "pathing.h"

namespace pfapp {

class EditEffects;

class MapView : public draw::View {
public:
    using draw::View::compose;  // (compose() below draws a chunk; the text composition handler stays visible)
    MapView();
    ~MapView() override;

    // The active document changed (or was closed): its camera, its chunks.
    void setDocument(Document* d);
    // The map's tiles or units changed: the chunks the last edit touched (all when it was not bounded).
    void mapChanged();
    // The picture changed without the map (the grid, an overlay, the artwork).
    void redrawAll();

    // --- the camera
    void fit();
    void zoomStep(int dir);              // about the middle of the view
    void zoomTo(int percent);
    void centreOn(int tx, int ty, bool glide = true);  // (a drag on the minimap: at once)
    void fitRect(int x, int y, int w, int h);
    int zoomPercent() const;
    // The camera's motion (StarDraft's VIEW-24 and VIEW-27): with View > Map Motion's Smooth zoom on, a zoom glides to
    // its rung in about a tenth of a second and more notches move the goal on; with Smooth pan on, a jump to a place
    // (Fit, a zoom key, Find a Unit, the minimap, Go to Start) glides there in about a fifth, and the arrow keys and the
    // wheel's notches glide their step. A drag, a trackpad's scroll or another map stops a glide. Snapshots have none.
    void stopGlide();
    bool gliding() const { return glide_.on || zoomGlide_.on; }
    // The tiles on screen (for the minimap's frame), in fractional tiles.
    struct Viewport {
        double x = 0, y = 0, w = 0, h = 0;
    };
    Viewport viewport() const;

    int hoverX() const { return hoverX_; }
    int hoverY() const { return hoverY_; }
    void setWaterAnimated(bool on);
    bool waterAnimated() const { return waterOn_; }
    bool showReach = false;  // sight and range of the selected units
    // The pathing overlay (display_card.cpp): the walkable ground in islands, and the routes between start locations.
    bool showIslands = false;
    bool showRoutes = false;
    bool showSymmetryAxes = true;
    // The route to draw stronger (the Rush Distance card's row under the mouse or picked); -1: none.
    int highlightRoute = -1;
    // The ground and the routes for the map as it is now (computed again after an edit).
    struct Pathing;
    const Pathing& pathing();
    // The map's right-click menu at a point of the view (the Menu key and Shift+F10 open it at the hovered tile).
    void openContextMenu(draw::Point at) { showContextMenu(at); }

    // Leave the tool in hand (placement, a brush): Esc and a right click. true: something was left.
    bool leaveActiveTool();

    // Map > Resize Map: a frame over the map with eight handles (resize_tool.cpp). Enter applies, Esc leaves.
    void beginResize();
    bool resizing() const { return resize_.on; }
    void endResize();

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    draw::Cursor cursor(draw::Point) override;
    bool focusable() const override { return true; }
    void resized() override;
    void captureLost() override;

private:
    enum class Drag { None, Pan, Paint, Spray, Rect, Band, Move, Place, Stamp, Resize, Shape, Lasso };
    struct Chunk {
        draw::Bitmap bmp;
        bool dirty = true;
        int tilePx = PF_TILE_PX;  // what it was composed at: the game's 32, or the Remastered artwork's
    };
    static constexpr int kChunkTiles = 16;
    static constexpr int kMargin = 3;  // tiles composed round a chunk, so a big sprite over its edge is whole

    Editor* ed() const;
    pf_map* map() const;
    void syncViewport();
    void storeCamera();
    bool tileAt(draw::Point p, int& tx, int& ty) const;
    bool cornerAt(draw::Point p, int& cx, int& cy) const;
    draw::Rect tileRect(int tx, int ty, int w, int h) const;
    draw::Point centring() const;
    void compose(int cx, int cy, Chunk& ch);
    int composeTilePx() const;
    void ensureHdSprites();
    void dirtyTiles(int x, int y, int w, int h);

    void press(const draw::MouseEvent& e, int tx, int ty);
    void strokeAt(int tx, int ty);
    bool paintPointer(int tx, int ty);
    void endDrag();
    void wheel(const draw::MouseEvent& e);
    void showContextMenu(draw::Point at);
    void setHover(int tx, int ty);
    void sprayTick();
    void panTick();
    // The glides (map_view.cpp). A camera: the zoom (a percentage, between rungs while gliding) and the map point in
    // the view's middle, in tiles.
    struct Cam {
        double zoom = 100, cx = 0, cy = 0;
    };
    Cam camNow() const;
    void camSet(double zoom, double cx, double cy);
    // Glides to `to`; `land` makes the end exact (a fit stays a fit). `seconds`: the glide's length.
    void glideTo(Cam to, std::function<void()> land, double seconds = 0.22);
    // A jump to where a scratch view lands with `op` (a fit, a centring) applied to it.
    void glideOp(const std::function<void(pf_view*)>& op);
    void panBy(double dx, double dy);  // tiles: glides with Smooth pan on
    void zoomAt(int dir, int px, int py);  // a wheel's notch or a key: glides with Smooth zoom on
    void glideTick();
    bool smoothZoom() const;
    bool smoothPan() const;
    struct Glide {
        bool on = false;
        Cam from, to;
        double t = 0, seconds = 0.22;
        uint64_t last = 0;
        std::function<void()> land;
        int zoomWas = 0;
        double sxWas = 0, syWas = 0;
    } glide_;
    struct ZoomGlide {
        bool on = false;
        int goal = 100;
        int ax = 0, ay = 0;          // the anchor in the view
        double mx = 0, my = 0;       // the map point under it, in tiles
        double zoom = 100;           // where the glide is
        uint64_t last = 0;
        int zoomWas = 0;
        double sxWas = 0, syWas = 0;
    } zoomGlide_;
    int glideTimer_ = 0;
    // The middle button's other pan (View > Map Motion): the map scrolls toward the pointer while the button is held.
    bool autoscroll_ = false;
    uint64_t autoscrollLast_ = 0;
    void drawPathing(draw::Canvas& c);
    std::unique_ptr<Pathing> pathing_;
    bool applyShade(bool altDown);

    void drawOverlays(draw::Canvas& c);

    // resize_tool.cpp
    struct ResizeState {
        bool on = false;
        Editor::ResizeFrame frame, start;
        Editor::ResizeHandle handle = Editor::ResizeHandle::kNone;
        draw::Point pressAt{};
        int revision = 0;
        Document* doc = nullptr;
        Tool tool = Tool::kPaint;
        Mode mode = Mode::kTerrain;
        double camX = 0, camY = 0;  // the camera before the tool zoomed out, for Esc
        int zoom = 0;
    } resize_;
    bool resizeStillOn();
    Editor::ResizeHandle resizeHandleAt(draw::Point p) const;
    bool resizeMouse(const draw::MouseEvent& e);
    bool resizeKey(const draw::KeyEvent& e);
    void drawResize(draw::Canvas& c);
    void applyResize();
    int mapW_ = 0, mapH_ = 0;  // the size the view was set for: an undo can change it under the view

    // custom_terrain_tool.cpp: the stamp brush that places custom terrain
    void stampPress(int tx, int ty);
    void stampMove(int tx, int ty);
    void stampEnd();
    void drawStamp(draw::Canvas& c);
    void drawBrush(draw::Canvas& c);
    // The shape tools and the lasso (shape_tools.cpp): the press, the end of a drag, the ghost.
    void shapePress(const draw::MouseEvent& e, int tx, int ty);
    void shapeEnd(int& x, int& y) const;  // where the shape ends now: the pointer's tile, Shift's lock applied
    void shapeRelease(Drag d);
    void drawShapeGhost(draw::Canvas& c);
    bool cancelShape();
    void mapPoint(draw::Point p, double& fx, double& fy) const;  // in tiles, with the fraction
    void drawSelectionShape(draw::Canvas& c);
    // symmetry_window.cpp: the centre, the axes and the copies of what the pointer would do; the click that sets the
    // centre (true: the click was that).
    void drawSymmetry(draw::Canvas& c);
    bool pickSymmetryCentre(draw::Point p);

    Document* doc_ = nullptr;
    pf_view* view_ = nullptr;
    std::map<std::pair<int, int>, Chunk> chunks_;
    int composedTilePx_ = 0;
    int lastRevision_ = -1;
    int lastWaterPhase_ = 0;
    int waterTimer_ = 0;
    bool waterOn_ = false;
    void waterTick();
    void drawReach(draw::Canvas& c);

    Drag drag_ = Drag::None;
    draw::Point pressAt_{}, pointer_{};
    int anchorX_ = 0, anchorY_ = 0, lastX_ = -1, lastY_ = -1, hoverX_ = -1, hoverY_ = -1;
    pfwin::Editor::Pick rectPick_{};
    std::vector<uint8_t> rectBefore_;
    bool moveTookCheckpoint_ = false;
    int movePendingX_ = 0, movePendingY_ = 0;
    std::string moveRefusalSaid_;
    int shapeX_ = 0, shapeY_ = 0;  // the pointer's tile in a shape drag (may be off the map)
    std::vector<double> lasso_;    // the lasso's line so far, in tiles
    std::shared_ptr<draw::Bitmap> shapePicture_;
    uint64_t sprayStart_ = 0;
    int sprayTimer_ = 0, panTimer_ = 0;
    double panCamX_ = 0, panCamY_ = 0;
    bool rightConsumed_ = false;
    bool spaceDown_ = false;
    float pinchCarry_ = 1;
    // Immersive mode's feedback over the map (immersive.cpp), and the timer that paints it while it moves.
    std::unique_ptr<EditEffects> fun_;
    int funTimer_ = 0;
};

struct MapView::Pathing {
    const Document* doc = nullptr;
    int revision = -1;
    pfe::GroundMap ground;
    std::vector<pfe::StartPoint> starts;
    std::vector<pfe::Route> routes;
};

}  // namespace pfapp
