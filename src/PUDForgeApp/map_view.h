#pragma once
// The map: the core composes it in chunks of tiles, the canvas draws the chunks as bitmaps and the editing marks over
// them. Pan, zoom and the hovered tile go through the core's pf_view, so the zoom ladder and the pixel rounding are
// the same as every other client's.

#include <cstdint>
#include <map>
#include <set>
#include <memory>
#include <vector>

#include "app.h"

namespace pfapp {

class MapView : public draw::View {
public:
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
    void centreOn(int tx, int ty);
    void fitRect(int x, int y, int w, int h);
    int zoomPercent() const;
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

    // Leave the tool in hand (placement, a brush): Esc and a right click. true: something was left.
    bool leaveActiveTool();

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    draw::Cursor cursor(draw::Point) override;
    bool focusable() const override { return true; }
    void resized() override;
    void captureLost() override;

private:
    enum class Drag { None, Pan, Paint, Spray, Rect, Band, Move, Place };
    struct Chunk {
        draw::Bitmap bmp;
        bool dirty = true;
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
    bool applyShade(bool altDown);

    void drawOverlays(draw::Canvas& c);
    void drawBrush(draw::Canvas& c);
    void drawSelectionShape(draw::Canvas& c);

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
    uint64_t sprayStart_ = 0;
    int sprayTimer_ = 0, panTimer_ = 0;
    double panCamX_ = 0, panCamY_ = 0;
    bool rightConsumed_ = false;
    bool spaceDown_ = false;
    float pinchCarry_ = 1;
};

}  // namespace pfapp
