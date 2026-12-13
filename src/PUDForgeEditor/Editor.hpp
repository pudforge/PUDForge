// Editor state: tools, selection, and when to take undo checkpoints.
//
// A port of PUDForgeWeb's editor.mjs, and deliberately Win32-free for the same
// reason that file is DOM-free: the window layer translates events into these
// calls, and the tests drive the same calls with no window at all. Anything
// that is a rule about the *map* lives in the core.
//
// Compiled and tested on any platform, which is what lets half of the Windows
// client be verified on a machine with no MSVC.

#pragma once

#include <set>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfwin {

/// The halves of map making, which barely overlap: you are shaping terrain,
/// placing units, or saying where things may walk. The mode decides what the
/// palette shows.
enum class Mode { kTerrain, kUnit, kMovement };

/// What a click on the map does. Tools are grouped under the modes.
enum class Tool {
  kPaint,    ///< terrain mode: paint with the current brush
  kRect,     ///< terrain mode: drag out a rectangle to fill, copy or clear
  kSelect,   ///< unit mode: click or band-select units
  kPlace,    ///< unit mode: place the current unit
  kErase,    ///< unit mode: click to delete
  kWalkable, ///< movement mode: paint a movement class over whatever is drawn
  kShape,    ///< terrain mode: drag a line, a rectangle or an ellipse (shape_kind)
  kLasso,    ///< terrain mode: draw round the tiles to select
  kWand,     ///< terrain mode: click to select the connected tiles of a terrain
  kMeasure,  ///< terrain mode: a ruler or an area (measure_kind); reads the map, never edits it
};

/// What the shape tool paints (StarDraft's TER-32 to TER-35, on square tiles).
/// Contour is a drag's own path, Polygon the corners clicked one by one; both
/// close back to where they began.
enum class ShapeKind { kLine, kRect, kRectFilled, kEllipse, kEllipseFilled,
                       kContour, kContourFilled, kPolygon, kPolygonFilled };

/// What the measure tool measures (StarDraft's TER-121): a line in tiles, or
/// an area marked with the brush, a box or a polygon.
enum class MeasureKind { kLine, kBrush, kRect, kPolygon };

/// The one-at-a-time terrain flag views (StarDraft's TER-83, for Warcraft II's
/// tiles): what a tile allows or is made of.
enum class TerrainFlag { kWalkable, kBuildable, kWater, kForest, kRock, kWall };

/// What the magic wand counts as the same: the terrain (a lake and its shore
/// tiles that are mostly water), or the tile (the same terrain in all four of
/// its quarters, whichever drawing).
enum class WandMatch { kTerrain, kTile };

/// A tile rectangle. `w == 0` means "none" wherever one is optional.
struct TileRect {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
};

class Editor {
 public:
  /// Borrows `map`; the caller owns it and keeps it alive.
  explicit Editor(pf_map* map);
  /// Frees the clipboard fragment, which is the one thing the editor owns.
  ~Editor();
  Editor(const Editor&) = delete;
  Editor& operator=(const Editor&) = delete;

  void SetMap(pf_map* map);
  pf_map* map() const { return map_; }

  // ------------------------------------------------------------------ mode
  Mode mode() const { return mode_; }
  Tool tool() const { return tool_; }
  /// Which mode a tool belongs to. One place, so a tool added to one of them
  /// cannot be sorted differently by the two functions that ask.
  static Mode ModeOfTool(Tool tool);
  /// Switch mode, adopting its default tool unless the current one fits.
  void SetMode(Mode mode);
  /// Set the tool, switching mode when it belongs to the other one.
  void SetTool(Tool tool);
  /// The tool Escape or a right-click on the canvas backs out to.
  ///
  /// Painting is the tool a stray click costs an undo step on. It backs out
  /// *within* the mode: Escape while painting is not a request to edit units.
  /// @return the tool to switch to, or the current one when there is nothing
  ///         to back out of
  Tool ToolAfterCancel() const;

  // ----------------------------------------------------------------- brush
  /// Index into the core's brush list (pf_brush_terrain). The custom brush is
  /// index pf_brush_count(): one picked tile value, painted raw.
  int brush_index = 2;                  ///< grass, matching the web default
  int custom_tile = -1;                 ///< tile the custom brush paints
  int brush_size = 1;                   ///< tiles, one of pf_brush_size
  /// The bottom rung lays one corner of the grid rather than any whole tile,
  /// so it is aimed and previewed differently from every size above it.
  bool BrushIsCorner() const { return brush_size == PF_BRUSH_SIZE_CORNER; }

  /// The tiles the last edit touched, or empty when it was not bounded.
  ///
  /// Only painting fills this in; everything else leaves it empty, which is the
  /// honest answer — the canvas then recomposes the lot rather than guessing.
  const TileRect& touched() const { return touched_; }
  void ClearTouched() { touched_ = {}; }

  /// Move one rung up or down the brush-size ladder, and stop at its ends.
  ///
  /// Steps by index into the core's list rather than by tile, so a wheel notch
  /// is one rung and the same gesture covers 1 to 32 in a handful of turns.
  /// Clamped rather than wrapped: rolling past the top and landing back on a
  /// single tile is a way to paint something you did not mean to.
  /// @return the new size, or -1 when it was already at the end. Not 0: the
  ///         bottom rung *is* 0, so "did not move" needs a number no rung uses.
  int StepBrushSize(int dir);
  int brush_shape = PF_BRUSH_SQUARE;    ///< pf_brush_shape, or kShapeFill
  /// Fill is a shape in the sense that matters to the UI — "what does a click
  /// cover" — but it is not a pf_brush_shape, so it gets the next number.
  static constexpr int kShapeFill = PF_BRUSH_SCATTER + 1;
  /// Jumble (StarDraft's TER-25): each corner under the brush takes one of the
  /// terrains already under it, at random. Not a pf_brush_shape either.
  static constexpr int kShapeJumble = kShapeFill + 1;

  /// The brush's height in tiles when it is not linked to its width (TER-20),
  /// or 0 when it is: then the brush is as high as it is wide, as it always was.
  int brush_height = 0;
  bool BrushLinked() const { return brush_height <= 0; }
  /// The brush's reach across and down in tiles; the corner rung is one tile.
  int BrushWidth() const { return brush_size < 1 ? 1 : brush_size; }
  int BrushHeight() const { return BrushLinked() ? BrushWidth() : brush_height; }
  /// The tiles one dab covers at (x, y), unclipped and unscattered (a spray's
  /// disc whole), as x, y pairs: what the outline is drawn round.
  std::vector<std::pair<int, int>> BrushFootprint(int x, int y) const;

  /// One dab of Jumble at a tile, mirrored under the symmetry; between
  /// BeginStroke and EndStroke. Fewer than two terrains under the brush: nothing.
  bool JumbleAt(int x, int y);

  // ------------------------------------------- fill in patches (TER-26)
  /// More terrains for Fill: with any here, Fill lays the brush's terrain and
  /// these in patches over the region it floods. Not saved: a choice for now.
  std::vector<int> patch_terrains;
  /// Add a terrain to the patches, or take it out. @return whether it is in now
  bool TogglePatchTerrain(int terrain);
  /// How finely the patches are cut, 1 (the largest) to 10 (single tiles).
  int patch_mix = 5;
  /// Which of `terrains` a tile gets: the terrain of the nearest of a jittered
  /// grid of points, so patches are blobs about (11 - mix) tiles across.
  /// Deterministic from the position and the seed.
  static int PatchTerrainAt(const std::vector<int>& terrains, int mix, int x, int y, uint32_t seed);

  // ------------------------------------------- terrain mask (TER-29)
  /// Paint only over these terrains (Alt+click in the palette); empty: over
  /// everything. A dark shade counts as its light one. Not in the map.
  std::set<int> paint_only_over;
  /// Add or take out a terrain. @return whether it is in the mask now
  bool TogglePaintOnlyOver(int terrain);
  /// Whether the mask lets painting change a tile showing this terrain.
  bool MaskAllows(int terrain) const;

  // ------------------------------------------ protected terrain (TER-42/43)
  /// Protected tiles keep their tiles through every terrain edit. The mask is
  /// the user's, kept in the settings under the map's name, never in the PUD;
  /// so it is not in the map's undo either.
  bool Protected(int x, int y) const;
  /// Protect (or unprotect) the selected tiles. @return tiles that changed
  int ProtectTerrainSelection(bool on);
  int protected_count() const { return protected_count_; }
  void ClearProtection() { protected_.clear(), protected_count_ = 0; }
  /// The mask as text ("WxH:" then run lengths, starting with an unprotected
  /// run), and back. A mask of another size is not used.
  std::string ProtectionSettings() const;
  void LoadProtectionSettings(const std::string& text);

  /// Mix is the third shade, beside Light and Dark.
  ///
  /// Painting one flat shade leaves a map flat where a shipped one is mottled:
  /// across Blizzard's 35 forest maps 28.4% of shaded terrain is the dark member
  /// of its pair, and a map painted in one shade is 0%. Each tile takes
  /// whichever of the pair the core's noise gives it, as the stroke lays it.
  ///
  /// Asking per tile rather than re-shading the stroke's bounding box afterwards
  /// means nothing outside the stroke can be reached and no settled tile is
  /// picked twice.
  ///
  /// Exclusive with `paint_dark` in the panel: the three are one question.
  bool mix_shades = false;

  /// Whether the brush lays the dark drawing of a terrain that has two.
  ///
  /// One cell per terrain and a switch, as PUDDraft had it. Carrying both as
  /// separate cells meant ten brushes for seven terrains, with the pairs sitting
  /// next to each other looking like different things.
  bool paint_dark = false;
  /// Shift, held, borrows the other shade for as long as it is down. Kept
  /// apart from `paint_dark` so letting go puts the switch back rather than
  /// leaving it where the last stroke happened to need it.
  bool shade_flipped = false;
  bool DarkWanted() const { return paint_dark != shade_flipped; }

  int TerrainOfBrush() const;
  bool BrushIsCustom() const { return brush_index >= pf_brush_count(); }
  /// Adopt a brush, from the palette or the ring.
  ///
  /// The palette only offers the light member of each pair, so a dark brush —
  /// which the ring and a restored setting can both still name — becomes the
  /// light one with the shade switch on. Otherwise the palette would have no
  /// cell to show as selected.
  void SetBrush(int index);
  /// What the status bar should say about the brush now selected, in UTF-8.
  /// Here rather than in the panel because two places ask: the palette when it
  /// is clicked, and the canvas when the eyedropper picks.
  std::string BrushName() const;

  // ------------------------------------------------------------------ unit
  int placing_type = 0;
  int placing_owner = 0;

  // ----------------------------------------------------------------- view
  int unit_filter = PF_UNITS_ALL;       ///< pf_unit_filter
  int overlay = PF_OVERLAY_NONE;        ///< pf_overlay, as the View menu set it

#ifdef PF_ENABLE_HD_ART
  /// Tile size the Remastered artwork is cached at, or 0 for the game's own
  /// sprites. Not a switch: the number is the whole choice, because it buys
  /// sharpness with memory and there is no answer that is right for everyone.
  /// 64 keeps a map crisp to 200% for about 69 MB; 96 reaches 300% for 154.
  ///
  /// Only ever 0, 64 or 96 — HdArtTilePx() clamps whatever was restored.
  int hd_art_tile_px = 0;

  /// The restored setting, made safe. A number from an older build, a hand-
  /// edited registry or a future release lands on the nearest rung we know.
  static int ClampHdArtTilePx(int px) {
    if (px >= 96) return 96;
    return px >= 64 ? 64 : 0;
  }
#endif

  /// The layer the canvas should actually draw.
  ///
  /// Movement mode shows its own layer whatever the View menu says, because
  /// painting a layer you cannot see is a guess rather than a tool. Every other
  /// mode shows what was chosen, so leaving movement mode puts the choice back
  /// without anything having to remember it.
  ///
  /// Derived rather than assigned. It used to be written when the mode changed
  /// and put back when it changed again, which held only for the one path that
  /// did the putting back: five other places set unit mode directly and the
  /// overlay stayed on over the artwork until View, Layer, None was picked by
  /// hand. A rule kept in step by hand across six call sites is a rule that is
  /// eventually wrong.
  int VisibleOverlay() const {
    return mode_ == Mode::kMovement ? PF_OVERLAY_MOVEMENT : overlay;
  }
  bool show_grid = false;
  /// The grid's cell in tiles and where it starts (View > Grid Size). A cell of
  /// one tile is the core's own grid; a bigger one is drawn over the map.
  int grid_cell_w = 1, grid_cell_h = 1, grid_offset_x = 0, grid_offset_y = 0;
  /// What the map leaves out (View > Map Content): pf_hide_layer bits.
  int hidden_layers = 0;

  // --------------------------------------------------------------- options
  /// Defaults match PUDDraft's: fitting on, illegal placement off.
  bool auto_fit_edges = true;
  /// Painting terrain removes units it strands, unless set.
  bool keep_stranded_units = false;
  bool mark_special_units = false;
  /// Outline units by their active/passive flag. Off by default: it is a
  /// thing to turn on while checking a map, not a way to look at one.
  bool show_activity = false;

  /// Offer every race's units in the palette, whatever the chosen player is.
  ///
  /// Off by default, and off is the honest default: of 33,838 units under a
  /// human or orc player across 556 shipped maps, exactly 71 sit under a player
  /// of the other race and every one is a named hero. A footman under an orc
  /// player is not a thing mappers make; it is a thing they do by accident.
  ///
  /// Off, the palette shows the chosen player's race plus what belongs to nobody
  /// in particular, and handing a unit across converts it. On, nothing is
  /// filtered and nothing is converted. See OffersUnit and TypeForOwner.
  bool show_all_races = false;

  /// Offer the units an editor normally keeps back: the five slots the game has
  /// no unit for, the runtime leftovers — corpses, rubble — and the two
  /// campaign workers. The membership is PUDDraft's "Unused/Special Units"
  /// submenu; see `overrides/hidden_units.cpp` for what is in it and why.
  ///
  /// Off by default, because placing one of the dead slots crashes the game.
  /// Opt-in rather than forbidden, because people really do build maps with
  /// these — and this governs only what the palette and the Units menu offer,
  /// never what a file may hold. A map that already contains one has always
  /// loaded, edited and saved unchanged whatever this says.
  ///
  /// The two wall-as-unit ids stay hidden even with this on. Walls are terrain
  /// in this editor, so a second way to place one that does not auto-tile makes
  /// walls the wall tool cannot fix — which is a bug, not a choice.
  bool offer_unused_units = false;

  /// The three escape hatches from the placement rules.
  ///
  /// Accessors rather than fields, and the setters push straight down: the rules
  /// are the core's, because paste has to obey them too and never comes through
  /// this class. A public bool would be a second copy of state that only took
  /// effect if somebody remembered to call something — the drift that let paste
  /// stack units in the first place.
  ///
  /// Kept here as well as on the map so a map swap can re-apply them.
  bool allow_illegal_placement() const { return allow_illegal_placement_; }
  /// Stacking is legal in the format, but placing a second unit on top of one
  /// you cannot see is almost always a slip.
  bool allow_stacked_units() const { return allow_stacked_units_; }
  void SetAllowIllegalPlacement(bool on) {
    allow_illegal_placement_ = on;
    ApplyPlacementOption();
  }
  void SetAllowStackedUnits(bool on) {
    allow_stacked_units_ = on;
    ApplyPlacementOption();
  }

  /// Which drawings of a terrain painting may use; PF_VARIATION_PLAIN by
  /// default — a whole map painted with rocks in it looks like a mistake.
  void SetVariationPolicy(int policy);
  int variation_policy() const { return variation_policy_; }

  /// Push the placement option down to the core, which enforces it.
  void ApplyPlacementOption();

  // ------------------------------------------------------- saved options
  /// One preference that outlives a session: the key it is stored under, what
  /// a fresh install gets, and the two halves of reaching it.
  ///
  /// Capture-less lambdas, so this is a plain table of function pointers and
  /// the host needs nothing from us but a loop.
  struct Option {
    /// Never renamed. The name in a user's settings is the only link between
    /// what they chose last time and what they get this time.
    const char* name;
    int fallback;
    int (*get)(const Editor&);
    void (*set)(Editor&, int);
  };

  /// Every option the host should save and restore, in one place.
  ///
  /// A table rather than a line each at two call sites in the window: the four
  /// unit-placement options shipped unsaved because adding an option and
  /// remembering to persist it were separate edits, the second in a file no
  /// test can reach. `saved_options_round_trip` reaches this one.
  static const std::vector<Option>& SavedOptions();

  // -------------------------------------------------------------- symmetry
  //
  // Every edit is repeated at each copy of the symmetry group: the mirrors and
  // turns together, about a centre. The math is Symmetry.hpp's; what lives here
  // is the user's choice and what each copy does with an owner.

  /// Mirror axes (pf_mirror flags). They combine; kNone clears them all.
  int mirrors = PF_MIRROR_NONE;
  /// Turn one mirror on or off; PF_MIRROR_NONE clears mirrors and turns.
  int ToggleMirror(int flag);

  /// 1 (no turn), 2 (half turn) or 4 (quarter turns).
  int symmetry_turns() const { return sym_turns_; }
  /// Refuses 4 on a map that is not square, with last_refusal set: a quarter
  /// turn makes a tall map wide, so most of every copy would be off the map.
  bool SetSymmetryTurns(int turns);

  /// The centre in half tiles (2 * x), or -1 for the map's middle. Snapped to
  /// whole and half tiles by being whole numbers of half tiles.
  void SetSymmetryCentre(int x2, int y2);
  bool SymmetryCentreIsDefault() const { return sym_cx2_ < 0 || sym_cy2_ < 0; }
  /// The centre the copies are made about, in half tiles: the one set, or
  /// the map's middle, then snapped so no copy lands between tiles.
  void SymmetryCentre(int& x2, int& y2) const;
  /// The next click on the map sets the centre rather than editing.
  bool picking_symmetry_centre = false;

  /// Every op the current settings generate (SymOp), identity first,
  /// whether its copy is on or not.
  std::vector<int> SymmetryGroupOps() const;
  /// The copies an edit is repeated at: the group without the identity and
  /// without the copies switched off.
  std::vector<int> SymmetryCopies() const;
  bool SymmetryActive() const { return !SymmetryCopies().empty(); }
  bool SymmetryCopyOn(int op) const { return !(sym_copies_off_ & (1u << op)); }
  void SetSymmetryCopyOn(int op, bool on);

  /// Who a unit of `owner` belongs to at the copy made by `op`. The user's
  /// table where it says, otherwise the copy's place in the group moves the
  /// owner along the players in use: in a two-player half turn, player 1's
  /// unit is player 2's at the turned copy. Neutral and unused slots stay.
  int SymmetryOwner(int op, int owner) const;
  int DefaultSymmetryOwner(int op, int owner) const;
  /// -1 puts the default back.
  void SetSymmetryOwner(int op, int owner, int becomes);
  int SymmetryOwnerSetting(int op, int owner) const { return sym_owner_[op][owner & 7]; }
  /// The players whose slot is in use (OWNR anything but nobody), in order.
  std::vector<int> PlayersInUse() const;

  /// Where a footprint lands at the copy `op`; false when any of it is off
  /// the map.
  bool SymmetryRect(int op, const TileRect& in, TileRect& out) const;

  /// The settings as one line of text, for the user's settings under the
  /// map's name (never in the map file), and back. Load ignores what it does
  /// not know, so a newer build's line still loads.
  std::string SymmetrySettings() const;
  void LoadSymmetrySettings(const std::string& text);
  /// Units of the last placement's copies that could not stand.
  int symmetry_refused() const { return sym_refused_; }

  // ------------------------------------------------------------- undo/redo
  /// Snapshot before a change, unless one has already been taken for the action
  /// in progress — a mirrored placement is several calls and must still be one
  /// step in the history.
  ///
  /// `name` is what the History panel and the Undo menu item call the step, so
  /// it is short user-facing English ("Paint Terrain", "Move 3 Units").
  void Checkpoint(const char* name);
  /// Undo or redo until `position` steps are applied, as one action.
  bool GoToHistory(int position);
  /// A step's name; an unnamed one reads "Edit" rather than nothing.
  std::string HistoryName(int step) const;
  int HistoryCount() const { return map_ ? pf_map_history_count(map_) : 0; }
  int HistoryPosition() const { return map_ ? pf_map_history_position(map_) : 0; }
  bool CanUndo() const { return map_ && pf_map_can_undo(map_) != 0; }
  bool CanRedo() const { return map_ && pf_map_can_redo(map_) != 0; }
  bool Undo();
  bool Redo();

  // ------------------------------------------------------------- painting
  /// One stroke, one undo step: begin on button-down, end on button-up.
  void BeginStroke();
  bool StrokeActive() const { return stroke_; }
  /// Paint at a tile with the current brush, mirrored under the symmetry.
  /// Must sit between BeginStroke and EndStroke.
  bool PaintAt(int x, int y);
  /// Paint one corner of the grid, mirrored under the symmetry.
  ///
  /// Corner coordinates, not tile ones — see pf_map_paint_corner. Used instead
  /// of PaintAt when the size is on the bottom rung, because a corner is not a
  /// tile and rounding it to one is what makes a half-tile mark impossible.
  /// Shape is ignored: a single corner has nothing to scatter or round off.
  bool PaintCornerAt(int cx, int cy);
  /// One puff of a held scatter brush, at the density the press built up to.
  bool SprayAt(int x, int y, int held_ms);
  /// Ends the stroke: drops stranded units, rebuilds regions.
  /// @return units removed for standing on terrain that no longer holds them
  int EndStroke();

  /// Flood the region under a tile with the current brush, bounded by the
  /// terrain rectangle when there is one.
  bool FillAt(int x, int y);

  // ------------------------------------------------------------ shape tools
  //
  // StarDraft's shape tools on square tiles. A drag from (x0, y0) to (x1, y1)
  // paints at the release, as one undo step; the map view draws the footprint
  // while it goes on. Line and the outlines lay the brush (its size and shape)
  // along their tiles; the filled shapes lay the tiles whose middle is inside.

  /// What the shape tool draws.
  ShapeKind shape_kind = ShapeKind::kLine;
  /// The step's name in the history ("Line", "Filled Ellipse").
  static const char* ShapeName(ShapeKind kind);
  /// Shift: a line to the nearest of the eight directions, a box to a square
  /// (so an ellipse to a circle), from the press at (x0, y0).
  static void ConstrainShape(ShapeKind kind, int x0, int y0, int& x1, int& y1);
  /// The shape's own tiles, before the brush: the line, the outline or the
  /// inside, as x, y pairs. Not clipped to a map.
  static std::vector<std::pair<int, int>> ShapeCells(ShapeKind kind, int x0, int y0, int x1, int y1);
  /// The tiles a drag would paint, clipped to the map: the cells with the
  /// brush laid on them, and with `copies`, the symmetry's copies too.
  std::vector<std::pair<int, int>> ShapeFootprint(ShapeKind kind, int x0, int y0, int x1, int y1,
                                                  bool copies = true) const;
  struct ShapeResult {
    int painted = 0;   ///< tiles painted (the copies included)
    int stranded = 0;  ///< units removed for standing on what changed
  };
  /// Paint the shape with the current terrain, as one undo step named after
  /// it. A shape wholly off the map paints nothing and costs no step.
  ShapeResult PaintShape(ShapeKind kind, int x0, int y0, int x1, int y1);

  /// Contour and Polygon: a closed path through points in tile units (x, y
  /// pairs, with the fraction). The outline is the tiles along its sides; the
  /// filled form adds the tiles whose middle is inside.
  static bool IsPathShape(ShapeKind kind) {
    return kind == ShapeKind::kContour || kind == ShapeKind::kContourFilled ||
           kind == ShapeKind::kPolygon || kind == ShapeKind::kPolygonFilled;
  }
  static std::vector<std::pair<int, int>> PathCells(ShapeKind kind, const std::vector<double>& xy);
  std::vector<std::pair<int, int>> ShapeFootprint(ShapeKind kind, const std::vector<double>& xy,
                                                  bool copies = true) const;
  ShapeResult PaintShape(ShapeKind kind, const std::vector<double>& xy);
  /// The tiles whose middle is inside a polygon (even-odd), map-sized, as the
  /// lasso takes them.
  std::vector<uint8_t> PolygonMask(const std::vector<double>& xy) const;

  /// Repaint every tile of the clicked terrain, not just the region touching
  /// it — the bucket held down, which is what Shift means here.
  ///
  /// Scoped like the other bulk edits: the terrain selection when there is one,
  /// the whole map when there is not.
  /// @return tiles changed
  int FillTerrainEverywhere(int x, int y);

  /// Adopt the terrain under a tile as the current brush.
  ///
  /// When no brush lays that terrain — a decorated or wall-detail group the
  /// corner model never produces on its own — the custom brush adopts the exact
  /// tile instead. False when there is nothing under the pointer.
  bool PickBrush(int x, int y);

  /// The unit-mode eyedropper: adopt the type and owner of the unit under a
  /// tile as what the next placement will be.
  ///
  /// The same act as PickBrush, and worth having for the same reason: finding a
  /// unit again in a palette of a hundred and ten is slower than pointing at it.
  /// @return the unit's index, or -1 when nothing is there
  int PickUnitType(int x, int y);

  /// The same, aimed at a unit already found rather than at a tile.
  ///
  /// What Duplicate is: the selection says which unit, so there is no tile to
  /// hit-test and no way for the answer to be a different unit.
  /// @return `index` when it named a unit, or -1
  int PickUnitTypeOf(int index);

  bool InBounds(int x, int y) const;

  // ------------------------------------------------------------ selection
  const std::set<int>& selected() const { return selected_; }
  bool HasSelection() const { return !selected_.empty(); }
  /// The single selected unit index, or -1 when zero or several.
  int SelectedUnit() const;
  /// Select the unit under a tile; `additive` toggles instead of replacing.
  /// @return the unit's index, or -1
  int SelectAt(int x, int y, bool additive);
  /// Every unit whose footprint overlaps the rectangle.
  int SelectInRect(const TileRect& rect, bool additive);
  int SelectAll();
  int InvertSelection();
  /// Every unit in a pf_unit_group.
  int SelectGroup(int group, bool additive);
  int SelectOwner(int owner, bool additive);
  /// Every unit sharing a type (or an owner) with the current selection.
  int SelectSameType();
  int SelectSameOwner();
  void ClearSelection() { selected_.clear(); }
  /// Exactly these units (a pick in the units list, the next unit of a stack).
  void SelectOnly(int index) { SelectIndices({index}); }
  void SelectIndices(const std::vector<int>& indices) {
    selected_.clear();
    for (int i : indices)
      if (map_ && i >= 0 && i < pf_map_unit_count(map_)) selected_.insert(i);
  }

  // ---------------------------------------------------------------- units
  /// Why a unit of `type` cannot stand at (x, y), or empty when it can. Asked
  /// before editing, so a refusal costs no undo step. `ignore` holds indices
  /// that do not count as in the way — a unit being moved must not block itself.
  std::string PlacementRefusal(int x, int y, int type,
                               const std::vector<int>& ignore = {}) const;

  /// Whether a pasted unit of `type` would actually land at (x, y).
  ///
  /// The same rule as placing by hand, because paste runs the same check — it
  /// did not always, which is how a fragment came to drop units on top of units.
  /// Nothing is being moved here, so nothing is ignored.
  ///
  /// A fragment carries terrain or units and never both, so the terrain a pasted
  /// unit lands on is the terrain that is there now.
  bool PasteWouldPlace(int x, int y, int type) const;

  /// Top-left tile for a unit whose centre should sit under the cursor.
  void PlaceOrigin(int x, int y, int type, int& ox, int& oy) const;

  /// Place the current unit and its reflections, as one undo step. The
  /// reflections are best-effort; the return value is what the hand asked for.
  /// @return the placed unit's index, or -1 with last_refusal set
  int PlaceUnit(int x, int y);

  /// A drag that lays units, from button-down to button-up.
  ///
  /// A line of trees is a drag, and one that costs thirty undo steps is one
  /// nobody uses twice, so the run is a single checkpoint however many land.
  ///
  /// Refusals are counted rather than spoken: dragging a footman across a
  /// coastline refuses at every water tile.
  void BeginPlacementRun();
  bool PlacementRunActive() const { return placing_run_; }
  /// Ends the run. @return how many units it placed
  int EndPlacementRun();
  /// How many placements the run turned down. Meaningful after EndPlacementRun.
  int run_refused() const { return run_refused_; }

  /// Leave unit placement: Escape and the right button both mean "stop arming
  /// the next click", and selecting is what a map maker wants next.
  ///
  /// Here rather than in the window because an open placement drag has to be
  /// closed with it — the right button arrives while the left may still be down,
  /// and a run left open would let the next placement join a finished gesture's
  /// undo step.
  /// @return true when the tool changed, so the caller knows to say so
  bool LeavePlacement();

  /// Shift the whole selection by a tile delta, all or nothing, so a group
  /// shoved against a coastline does not smear along it. `checkpoint` is the
  /// caller's to decide: a drag is one edit made of many of these.
  bool MoveSelectionBy(int dx, int dy, bool checkpoint);

  /// Delete the whole selection as one undo step.
  bool DeleteSelected();
  /// Delete the unit under a tile.
  bool EraseAt(int x, int y);
  /// Turn every selected unit active or passive, as one undo step.
  ///
  /// Resources are left alone: their value is an amount, not a flag. False
  /// when nothing is selected or every selection already holds that state.
  bool SetSelectedActivity(int active);

  /// 1 active, 0 passive, -1 when the selection is mixed, empty or all
  /// resources - which is what the menu reads to put a mark against one item.
  int SelectedActivity() const;

  /// Reassign every selected unit to another player slot.
  ///
  /// With `show_all_races` off this can change *what* the units are as well as
  /// whose (see TypeForOwner), and a conversion is a remove and an add, so the
  /// selection is re-found by position afterwards rather than kept by index.
  bool SetSelectedOwner(int owner);

  /// Give one unit to a player and set the single number the format keeps for
  /// it, as one edit. The unit inspector's OK, in other words.
  ///
  /// Here rather than in the dialog so the counterpart rule is written once:
  /// this is the other way a unit changes hands, and the two disagreeing is how
  /// a Footman ends up under an orc player.
  /// @return the unit's index afterwards, which a conversion moves, or -1
  int SetUnitOwnerAndValue(int index, int owner, int value);

  /// Which misplacement checks the current options are asking for, as
  /// pf_misplaced flags.
  ///
  /// Off the map is always one of them: a unit outside its own map is broken
  /// however the options are set. The other two are the escape hatches read
  /// back — somebody who has turned stacking on is not to be asked whether to
  /// delete the units they stacked on purpose.
  int MisplacementChecks() const;

  /// How many units those checks find. Nothing is changed.
  int MisplacedUnitCount() const;

  /// Delete them, as one undo step. Returns how many went.
  int RemoveMisplacedUnits(int checks);

  /// Whether a palette should list this type at all, before any player filter.
  ///
  /// The catalogue question, where OffersUnit is the chosen-player one; a
  /// palette asks both, and the quick pick asks this one alone.
  ///
  /// Static, and `with_unused` is passed rather than read off the instance,
  /// because the quick pick has no Editor to ask and answering the question
  /// twice in two places is how the grid and the search end up disagreeing
  /// about what exists.
  static bool ListsUnit(int type, bool with_unused);

  /// Whether the units palette should offer this type for the chosen player.
  ///
  /// True for everything with `show_all_races` on. Otherwise neutral units and
  /// heroes always, anything else only when its race is the chosen player's —
  /// which takes the start-location markers with it. A player slot with no race
  /// is not a filter anybody could act on, so it offers everything.
  bool OffersUnit(int type) const;

  /// What a unit of `type` becomes when handed to `owner`, or `type` itself.
  ///
  /// Only ever different with `show_all_races` off. Heroes have no opposite
  /// number and stay as they are; so does anything whose counterpart could not
  /// stand where it is, because losing the unit is worse than a mismatched one.
  int TypeForOwner(int type, int owner, int x, int y) const;

  /// Re-arm the placement tool after the chosen player may have changed.
  ///
  /// With the filter on, choosing an orc player while holding a Footman takes it
  /// out of the palette, and leaving it armed means the palette shows nothing
  /// selected while a click still lays a Footman for an orc player.
  /// @return whether `placing_type` moved
  bool RetargetPlacingType();

  /// Bounding box of the selection in tiles. Empty when nothing is selected.
  TileRect SelectionBounds() const;

  // ---------------------------------------------------- terrain selection
  //
  // A persistent selection of tiles, separate from the unit selection because
  // the two are edited independently — PUDDraft kept two for the same reason.
  //
  // A region rather than a rectangle: one drag still makes a rectangle, shift
  // adds another and alt takes one away, so an L round a base is two drags
  // rather than impossible. The cost is that "the selection" and "the box round
  // it" are two questions, and whatever can only work on a box says so.

  /// How a drag combines with what is already selected.
  enum class Pick { kReplace, kAdd, kSubtract };

  /// The box around everything selected. Empty when nothing is.
  const TileRect& terrain_selection() const { return terrain_selection_; }
  /// Whether this particular tile is in the selection.
  bool TerrainSelected(int x, int y) const;
  /// How many tiles are selected, which is what the status bar counts: a
  /// region's area is not its box's, and the difference is the whole point.
  int terrain_selected_count() const { return terrain_selected_count_; }
  /// Whether the selection is exactly its own box, so a caller that can only
  /// act on a rectangle knows whether it is about to act on more than was
  /// asked for.
  bool TerrainSelectionIsRect() const {
    return terrain_selected_count_ == terrain_selection_.w * terrain_selection_.h;
  }

  /// Take a dragged rectangle into the selection, however `how` says.
  void SelectTerrain(int x, int y, int w, int h, Pick how = Pick::kReplace);

  /// The mask itself, for a caller that has to put it back.
  ///
  /// A drag is live, and adding to a selection means adding to what was there
  /// *before the drag*, not to what the last mouse move left — so the canvas
  /// keeps a copy from button-down and restores it each move. Nothing else has
  /// any business with these two.
  const std::vector<uint8_t>& TerrainMask() const { return terrain_mask_; }
  void SetTerrainMask(const std::vector<uint8_t>& mask) {
    terrain_mask_ = mask;
    RebuildTerrainBounds();
  }
  void SelectAllTerrain();
  void ClearTerrainSelection();
  /// Fill every selected tile with the current brush, as one undo step.
  int FillTerrainSelection();

  /// The tools a terrain selection belongs to: picking one keeps the
  /// selection, picking any other drops it.
  static bool IsTerrainSelectTool(Tool t) {
    return t == Tool::kRect || t == Tool::kLasso || t == Tool::kWand;
  }
  /// The lasso: the tiles whose middle is inside the polygon, in tile units
  /// (x, y pairs; the last point joins the first). @return tiles inside it
  int SelectPolygon(const std::vector<double>& xy, Pick how = Pick::kReplace);
  /// The magic wand: the tiles reachable from (x, y) through their four sides
  /// over tiles that match the clicked one. @return tiles reached
  int SelectConnected(int x, int y, WandMatch match, Pick how = Pick::kReplace);
  /// What the wand would reach, as a map-sized mask, without selecting it.
  std::vector<uint8_t> ConnectedTiles(int x, int y, WandMatch match) const;
  /// Every tile not selected, and none that is.
  void InvertTerrainSelection();
  /// Grow (`by` > 0) or shrink (`by` < 0) the selection by whole tiles, the
  /// eight neighbours each step. The map's edge does not shrink a selection
  /// that reaches it. @return whether the selection changed
  bool GrowTerrainSelection(int by);

  /// Move the selected tiles by (dx, dy), as one undo step ("Move Tiles"): the
  /// tiles go as a paste goes, with the edges round them fitted; where they
  /// were takes the terrain round the selection. The selection goes with them.
  /// Refused, with last_refusal, when a tile would leave the map.
  /// @return tiles moved, or -1
  int MoveTerrainSelection(int dx, int dy);
  /// The terrain a move leaves behind: the one most of the tiles round the
  /// selection show.
  int MoveBackfillTerrain() const;

  // ------------------------------------------------ variations (TER-47)
  //
  // A tile value is a group (the high twelve bits) and a variation (the low
  // four): the same picture's other drawings.

  /// Whether the artwork has a picture for a tile value. Set by the host, which
  /// has the artwork; unset, every variation 0 to 15 counts.
  bool (*tile_drawable)(int tile) = nullptr;
  /// The drawable tiles of a tile's group, in order.
  std::vector<int> TileVariations(int tile) const;
  /// The next or previous variation of the tile under (x, y) and of its
  /// copies under the symmetry, as one undo step. Protected tiles stay.
  bool StepVariation(int x, int y, int dir);
  /// The groups in the tile selection, most tiles first, at most `max`.
  std::vector<int> SelectionGroups(int max = 6) const;
  /// Give every selected tile of `tile`'s group that drawing, and their
  /// copies the same variation, as one undo step. @return tiles changed
  int SetSelectionVariation(int tile);

  // --------------------------------------------- terrain flags (TER-83)
  bool TerrainFlagAt(TerrainFlag flag, int x, int y) const;

  // ----------------------------------------------------- measure (TER-121)
  MeasureKind measure_kind = MeasureKind::kLine;
  /// What an area holds, in tiles: all, those a footman can walk, those a
  /// building can stand on, and of those the ones no unit stands on.
  struct AreaCount {
    int all = 0, walkable = 0, buildable = 0, clear = 0;
  };
  /// Count the marked tiles of a map-sized mask.
  AreaCount MeasureArea(const std::vector<uint8_t>& mask) const;
  /// A ruler from tile middle to tile middle: its length in tiles, and how
  /// many tiles a line between them crosses (one a step of the longer axis).
  static double MeasureLength(double x0, double y0, double x1, double y1);
  static int MeasureLineTiles(int x0, int y0, int x1, int y1);

  // ------------------------------------------------------ acting in bulk
  //
  // PUDDraft's whole-map edits, and the web client's Tools menu. Each decides
  // what it would do before doing any of it, so an operation that changes
  // nothing costs no undo step.
  //
  // All of them respect the terrain rectangle when there is one: "the
  // selection, or the map" is the same rule the fill and the shade pass use.

  /// What a bulk edit did, so a caller can say so without counting again.
  struct BulkResult {
    int changed = 0;   ///< tiles painted, or units replaced
    int skipped = 0;   ///< units that could not stand as their new type
    int kept = 0;      ///< units deliberately left alone (heroes, mostly)
    int removed = 0;   ///< units the terrain change stranded and took away
  };

  /// Repaint every tile whose dominant terrain is `from` as `to`.
  ///
  /// Several passes, because painting one tile refits its neighbours and can
  /// undo a tile painted a moment ago; it settles within a few, and the cap
  /// stops a pair of terrains that cannot coexist from spinning.
  int ReplaceTerrain(int from, int to);
  /// How many tiles in scope have this dominant terrain. Asked before
  /// replacing so the sheet can say what it is about to touch.
  int CountTerrain(int terrain) const;

  /// Scatter a terrain across the scope as isolated single tiles — PUDDraft's
  /// Decorate Terrain, for breaking up a flat expanse with trees or rock.
  /// Deterministic from `seed`: a decoration you cannot reproduce is one you
  /// cannot review.
  ///
  /// What it scatters is mostly forest and rock, which nothing can walk on, so
  /// it strands units the way a brush stroke does and clears up after itself
  /// the same way — `keep_stranded_units` included. `removed` counts them,
  /// because a scatter that quietly deletes a base is worse than one that
  /// leaves a footman standing in a tree.
  /// @param density fraction of tiles to seed, 0..1
  BulkResult DecorateTerrain(int terrain, double density, uint32_t seed);

  /// Turn units of one type into another, keeping position, owner and value.
  /// Units that could not stand as the new type are left alone.
  ///
  /// `selected_only` narrows it to the current selection — off by default in
  /// the dialog, because the whole map is what the tool is for and a scope
  /// that follows an invisible selection is how you convert three units and
  /// wonder where the rest went. Passed rather than defaulted, so the caller
  /// has to have decided.
  BulkResult ReplaceUnitType(int from, int to, bool selected_only);

  /// How many units of a type the map holds, or the selection does. What the
  /// convert dialog says before the press, so the count and the conversion
  /// cannot disagree about what is in scope.
  int CountUnitsOfType(int type, bool selected_only) const;

  /// Swap a player to the other race: every unit becomes its opposite number
  /// and `SIDE` follows, since the two disagreeing is what makes a base
  /// unbuildable rather than merely odd. Heroes and unpaired units stay.
  BulkResult SwitchPlayerRace(int owner, int race);

  // ---------------------------------------------------------- movement
  //
  // `MOVE` is written by painting, so almost every tile agrees with the tile
  // under it. The interesting ones are the handful that do not: a bridge a
  // mapper made walkable, a shallow a mapper closed. Those are what these two
  // are about — counting them, and putting them back.

  /// Tiles whose stored movement disagrees with the tile beneath them, in the
  /// terrain rectangle or the whole map.
  int MovementOverrides() const;
  /// Put the scope's movement back to what its terrain implies, as one undo
  /// step. @return tiles changed
  int ResetMovement();

  /// The value the movement brush lays.
  ///
  /// One number rather than a class and a set of modifiers beside it. A class
  /// in the palette is a value; a bit toggled on is that value with a bit
  /// changed; and a value no class has a name for is still a value. Two pieces
  /// of state for one word is how a "no flying" switch and a palette cell come
  /// to disagree about what the next stroke writes.
  int movement_value = 0x0001;

  /// Take whatever the terrain under each tile implies instead, which is how a
  /// single override comes off where Reset Movement does the lot. Not a value,
  /// so it is not `movement_value`.
  bool movement_from_terrain = false;

  /// Adopt the movement value already on a tile, which is the eyedropper the
  /// terrain brush has. Reading a value off the map is how you find out what a
  /// map you did not write says, and then paint more of it.
  /// @return false outside the map
  bool PickMovement(int x, int y);

  /// Which palette cell to show as chosen: the class whose value this is, or
  /// -1 when the bits have been taken somewhere no class has a name for.
  int MovementClassIndex() const;

  /// The movement brush's reach in tiles. The corner rung is a mark on an
  /// intersection, and this layer holds one value per tile, so it rounds up to
  /// a tile rather than painting nothing.
  int MovementBrushSize() const;

  /// The value the movement brush would lay, or -1 for "match the terrain".
  int MovementBrushValue() const;

  /// Paint the movement class over a tile and the rest of the brush, mirrored
  /// under the symmetry. What is drawn there is not touched: this layer says
  /// where things may walk, and the two disagreeing is the point of the tool.
  ///
  /// Must sit between BeginStroke and EndStroke, like painting terrain.
  /// @return tiles whose value changed
  int PaintMovementAt(int x, int y);

  // ------------------------------------------------------------ clipboard
  //
  // The fragment holds corner terrains rather than tile values, so it can be
  // rotated and mirrored without the artwork facing the wrong way, and it
  // outlives the map it came from — pasting into a different map is the same
  // call. The core owns all of that; what lives here is *what the user meant*:
  // which rectangle, and whether a paste is pending.

  /// What a copy captures. Terrain and units are never both taken: a fragment
  /// that carries both drops both, so pasting a formation onto ground you
  /// wanted to keep repaints it. One or the other, and the mode decides which
  /// unless a menu item says otherwise.
  enum class Grab { kByMode, kTerrain, kUnits };

  /// Copy a rectangle. With no rectangle given, the terrain selection is used,
  /// then the unit selection's bounds.
  /// @return units captured, or -1 when there was nothing to copy
  int Copy(Grab what = Grab::kByMode, const TileRect& rect = {});

  /// Which of the copy box's tiles the selection actually asked for, or empty
  /// when it asked for all of them.
  std::vector<uint8_t> CopyMaskFor(const TileRect& box,
                                   const TileRect& explicit_rect) const;
  /// Copy the units inside the rectangle, then delete them.
  ///
  /// Units only, whatever the mode: there is no "empty" terrain to leave behind
  /// and blanking it to water would be a guess about what the author wanted.
  /// Putting terrain on the clipboard too made a cut and a copy paste
  /// differently for no reason anybody could see.
  int Cut(const TileRect& rect = {});
  bool HasClipboard() const { return clipboard_ != nullptr; }
  /// Whether the fragment carries terrain, so a caller can say which kind of
  /// paste is armed without asking the core about corners.
  bool ClipboardHasTerrain() const;
  /// Bumped whenever the fragment is replaced or turned, so a view that
  /// rasterises it for a preview knows when its picture is stale. The pointer
  /// alone will not do: a freed fragment and its replacement can share an
  /// address.
  int clipboard_revision() const { return clipboard_revision_; }
  /// Fragment size in tiles, so a preview can be drawn before committing.
  TileRect ClipboardBounds() const;
  const pf_clipboard* clipboard() const { return clipboard_; }

  /// Paste with the fragment's top-left at a tile, as one undo step.
  /// @return units placed, or -1 with last_refusal set
  int PasteAt(int x, int y);
  /// Hand the pending fragment to a player, before it lands.
  ///
  /// The same reading the placement tool gives a number key — "who is the next
  /// unit for" — asked of a paste, which is the strongest form of "next": the
  /// units are already picked and only their owner is still open. Races follow
  /// the way they do everywhere else, so a Footman copied out of a human base
  /// arrives as a Grunt in an orc player's hands.
  ///
  /// Nothing is written to the map: like a turn, this changes what the paste
  /// would drop. Answers how many units changed, so a caller can stay quiet
  /// about a fragment of terrain.
  int RetargetClipboard(int owner);

  /// Mirror, flip or rotate the pending fragment. Nothing is written to the
  /// map until it is pasted, so this is free to try.
  bool FlipClipboard();
  bool MirrorClipboard();
  bool RotateClipboard(int quarter_turns);

  /// Whether a paste is armed: the next canvas click drops the fragment.
  bool pasting() const { return pasting_; }
  /// Arm a paste. Drops the unit selection: the next click drops a fragment
  /// rather than acting on whatever was selected, and leaving marks around
  /// units the click will not touch says the opposite.
  void BeginPaste() {
    pasting_ = clipboard_ != nullptr;
    if (pasting_) ClearSelection(), stamping_ = false;
  }
  void CancelPaste() { pasting_ = false; }

  /// Whether a paste blends its seam into the surrounding terrain. PUDDraft
  /// offered the same choice, and both answers are right for different work:
  /// off to move a fragment intact, on to graft it into a coastline.
  bool fit_pasted_edges = true;

  // ------------------------------------------------ custom terrain (stamps)
  //
  // A stamp is tiles as they are, not corner terrains: it keeps the exact
  // drawings someone picked (a bridge end, a decorated shore), which a fragment
  // re-derived from its corners would not. The files are the host's
  // (custom_terrain.h); here is only the brush.

  struct StampBrush {
    int w = 0, h = 0;
    std::vector<uint16_t> tiles;  ///< w * h, row by row
    std::vector<uint8_t> mask;    ///< w * h: 1 where the stamp has a tile
    std::string name;
    bool has(int x, int y) const {
      return x >= 0 && y >= 0 && x < w && y < h && mask[size_t(y) * size_t(w) + size_t(x)];
    }
  };
  /// The terrain selection as a stamp: its box's tiles and its shape. False
  /// when nothing is selected.
  bool CaptureTerrainSelection(StampBrush& out) const;
  /// Hold a stamp: the next click on the map places it. Drops an armed paste
  /// and goes to the terrain brush, the tool a stamp stands in for.
  void ArmStamp(StampBrush stamp);
  void DisarmStamp();
  bool stamping() const { return stamping_; }
  const StampBrush& stamp() const { return stamp_; }
  /// The mode, the tool and the stamp put back as they were, without what
  /// SetMode, SetTool and ArmStamp do on the way (selections dropped, a paste
  /// cancelled). Only for a moment: a palette panel that is not the active one
  /// shows its own pick through the editor, and then the editor gets its own
  /// back (palette_state.h).
  void RestoreToolState(Mode mode, Tool tool, bool stamping, const StampBrush& stamp) {
    mode_ = mode, tool_ = tool, stamping_ = stamping, stamp_ = stamp;
  }
  /// Top-left tile for a stamp whose middle is under the pointer.
  void StampOrigin(int x, int y, int& ox, int& oy) const;

  /// A press and the drag after it, as one undo step ("Place Custom Terrain").
  void BeginStampRun();
  bool StampRunActive() const { return stamp_run_; }
  /// Place the stamp with its top-left at (ox, oy); the part off the map is
  /// left out. Tiles outside the mask keep the map's. With
  /// `fit_pasted_edges` the ground round it is refitted the way a paste's is.
  /// In a run, a place that overlaps the last one is skipped, so a drag lays a
  /// row of stamps rather than a smear.
  /// @return whether it placed
  bool PlaceStampAt(int ox, int oy);
  /// Ends the run: drops the units the stamps stranded, rebuilds regions.
  /// @return units removed
  int EndStampRun();
  int stamp_run_placed() const { return stamp_run_placed_; }

  // --------------------------------------------------------------- resize

  /// The sides Warcraft II offers. Its maps are square, and its own editor and
  /// the map properties page list exactly these.
  static const std::vector<int>& MapSizes();
  /// The allowed side nearest to `side`.
  static int SnapMapSize(int side);

  /// The new map as a square over the old one, in the old map's tiles. x and y
  /// go negative when ground is added on the left or at the top.
  struct ResizeFrame {
    int x = 0, y = 0, size = 0;
    bool operator==(const ResizeFrame& o) const { return x == o.x && y == o.y && size == o.size; }
    bool operator!=(const ResizeFrame& o) const { return !(*this == o); }
  };
  enum class ResizeHandle { kNone, kMove, kLeft, kRight, kTop, kBottom, kTopLeft, kTopRight, kBottomLeft, kBottomRight };
  /// The frame the tool starts with: the map as it is (a non-square map gets
  /// the allowed side nearest its larger one).
  ResizeFrame CurrentResizeFrame() const;
  /// A handle dragged by (dx, dy) tiles from where the drag began. A side or a
  /// corner keeps the opposite one where it was and snaps to an allowed side;
  /// the other axis follows from the top or the left, because the map stays
  /// square. kMove shifts the frame. The result is clamped.
  static ResizeFrame DragResizeFrame(const ResizeFrame& from, ResizeHandle handle, int dx, int dy, int map_w, int map_h);
  /// Keeps at least one tile of the old map inside the frame: a frame wholly
  /// off the map would throw everything away and keep nothing to place by.
  static ResizeFrame ClampResizeFrame(ResizeFrame f, int map_w, int map_h);
  /// How many units would not fit whole in the frame.
  int UnitsLostByResize(const ResizeFrame& f) const;
  /// "96 x 96, +16 left, -8 top": what each side gains or loses.
  static std::string ResizeReadout(const ResizeFrame& f, int map_w, int map_h);
  /// Make the map the frame, as one undo step ("Resize Map"). New ground is
  /// the core's fill; units outside go. Both selections are dropped: they are
  /// shapes on a grid that is gone.
  /// @return units removed, or -1 with last_refusal set when nothing changed
  int ResizeMap(const ResizeFrame& f);

  // ---------------------------------------------------------------- state
  /// Last thing that stopped an action, for the status line. Empty when the
  /// last action succeeded.
  std::string last_refusal;

  /// Bumped whenever the map changes, so views know to redraw and the title
  /// bar knows the file is dirty.
  int revision() const { return revision_; }
  /// Note that something outside the editor changed the map — a property
  /// sheet, say — so the views and the dirty marker catch up.
  void MarkMapChanged() { Bump(); }
  /// Bumped when the map is read anew rather than edited: another map, an
  /// undo, a redo, a step in the history. Immersive mode (edit_watch.h) hears
  /// an edit and stays quiet about these.
  int load_mark() const { return load_mark_; }
  /// The revision the file on disk has, set after open and save.
  void MarkClean() { clean_revision_ = revision_; }
  bool Dirty() const { return revision_ != clean_revision_; }

 private:
  /// The race half of TypeForOwner, with no opinion about where the unit is.
  /// Separate because re-arming the palette has no position to check against.
  int CounterpartFor(int type, int owner) const;
  /// Every position a point maps to under the current symmetry, itself first.
  std::vector<int> SymmetryPoints(int x, int y, int w = 1, int h = 1) const;
  /// The same with the op that made each, off-map copies dropped.
  struct SymSpot { int x, y, op; };
  std::vector<SymSpot> SymmetrySpots(int x, int y, int w, int h) const;
  /// The unit at the copy of `u` under `op`: same place as the copy, same
  /// type or its race counterpart. -1 when there is none.
  int SymmetryTwin(const pf_unit& u, int op) const;
  /// Indices of the twins of `units` at every copy, not in `units` itself.
  std::vector<std::pair<int, int>> SymmetryTwins(const std::vector<int>& units) const;
  /// The tiles the current brush covers at a point, as x,y pairs. Empty for a
  /// square brush, which the core paints from a size instead.
  std::vector<int> BrushPoints(int x, int y, int shape, double density);
  /// Paint one brush application (all shapes), mirrored. Walls included.
  bool PaintBrushAt(int x, int y, double density);
  bool PaintOne(int x, int y, int size);
  /// PaintOne with a terrain of its own rather than the brush's.
  bool PaintOneTerrain(int x, int y, int size, int terrain);
  /// The brush's tiles round (0, 0) when it is not the core's square: a
  /// box or a disc of BrushWidth x BrushHeight. Empty for the core's square.
  std::vector<std::pair<int, int>> BrushOffsets(int shape) const;
  /// One corner and its copies under the symmetry, in corner space.
  bool PaintCornerTerrain(int cx, int cy, int terrain);
  /// Fill with the patch terrains: the region under (x, y), and its copies.
  int FillPatchesAt(int x, int y);
  /// Lay a set of tiles with the brush as one named undo step.
  ShapeResult PaintCells(const char* name, const std::vector<std::pair<int, int>>& tiles);

  /// Tiles an edit must give back: protected ones, and with the mask, the ones
  /// it does not cover. Taken before the edit, put back after it.
  struct Guard {
    std::vector<int> at;          ///< y * width + x
    std::vector<uint16_t> tiles;  ///< what each held
    std::vector<uint16_t> moves;  ///< and its movement
    bool empty() const { return at.empty(); }
  };
  Guard TakeGuard(bool with_mask) const;
  /// Puts the guarded tiles back and fits the corners round them to theirs.
  /// @return tiles put back
  int KeepGuarded(const Guard& g);
  Guard stroke_guard_;
  std::vector<uint8_t> protected_;
  int protected_count_ = 0;
  /// Record a brush footprint as part of the current stroke.
  void MarkPainted(int x, int y, int size);
  /// Which drawing of a terrain to lay at a tile: the one asked for, or the
  /// mixture's answer for that tile when Mix is the shade in hand.
  int ShadedTerrain(int terrain, int x, int y) const;
  /// Which rectangle a copy or cut means, given what is selected.
  TileRect CopyBounds(const TileRect& rect) const;
  /// What a bulk edit acts on: the terrain selection's box, or the whole map.
  /// Paired with InBulkScope, which is what says whether a tile inside that
  /// box is really in the selection.
  TileRect BulkScope() const;
  /// Whether a tile is one a bulk edit should touch. True everywhere when
  /// nothing is selected, because then the scope is the map.
  bool InBulkScope(int x, int y) const;
  /// Recompute the box and the count from the mask, after it has been edited.
  void RebuildTerrainBounds();
  /// Indices of units the map cannot currently hold where they stand.
  std::set<int> StrandedNow() const;
  /// Drop units this stroke stranded — failing now but not at BeginStroke.
  int RemoveStrandedUnits();
  int PlaceOneUnit(int x, int y, int type = -1, int owner = -1);
  int sym_turns_ = 1;
  int sym_cx2_ = -1, sym_cy2_ = -1;
  unsigned sym_copies_off_ = 0;
  int sym_owner_[8][8];
  int sym_refused_ = 0;
  /// "Place Footman": what a placement is called in the history.
  std::string PlaceStepName() const;
  bool allow_illegal_placement_ = false;
  bool allow_stacked_units_ = false;
  void AfterHistoryStep();
  void Bump() { revision_++; }

  pf_map* map_ = nullptr;
  Mode mode_ = Mode::kTerrain;
  Tool tool_ = Tool::kPaint;
  int variation_policy_ = PF_VARIATION_PLAIN;
  std::set<int> selected_;
  /// Units already failing the placement check when the stroke began. A map's
  /// existing content is not this editor's to police: only what a stroke
  /// itself strands may be removed by it.
  std::set<int> pre_stranded_;
  /// The box around the selection, and which tiles inside it are really in it.
  ///
  /// One byte a tile, 16 KB at the largest map size, which is nothing next to
  /// answering "is this tile selected" without walking a list of rectangles.
  /// Empty when nothing is selected, so the common case costs nothing.
  TileRect terrain_selection_;
  std::vector<uint8_t> terrain_mask_;
  int terrain_selected_count_ = 0;
  pf_clipboard* clipboard_ = nullptr;
  int clipboard_revision_ = 0;
  bool pasting_ = false;
  StampBrush stamp_;
  bool stamping_ = false;
  bool stamp_run_ = false;
  bool stamp_run_checkpointed_ = false;
  int stamp_run_placed_ = 0;
  int stamp_last_x_ = 0, stamp_last_y_ = 0;
  bool stroke_ = false;
  /// What the current stroke has painted, so the shade pass covers that and
  /// not the whole map.
  TileRect painted_{};
  /// The union of every footprint painted since the canvas last asked.
  TileRect touched_{};
  /// And *which* tiles of that rectangle, one byte each.
  ///
  /// The rectangle alone is not enough: a stroke drawn diagonally has a bounding
  /// box far larger than the stroke, which is how mixing a dab of dirt used to
  /// come back having re-shaded the grass around it.
  std::vector<uint8_t> painted_mask_;
  /// Fixed, so the noise field is a property of position rather than of when
  /// you painted: strokes that overlap agree, and painting the same place
  /// twice does not reshuffle it.
  static constexpr uint32_t kShadeSeed = 0x5EEDu;
  bool grouping_ = false;
  /// A placement drag in progress, and what it has managed so far.
  bool placing_run_ = false;
  int run_placed_ = 0;
  int run_refused_ = 0;
  uint32_t scatter_seed_ = 1;
  int revision_ = 0;
  int clean_revision_ = 0;
  int load_mark_ = 0;
};

}  // namespace pfwin
