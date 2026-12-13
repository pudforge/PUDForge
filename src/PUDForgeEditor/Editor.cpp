#include "Editor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <sstream>

#include "Symmetry.hpp"

namespace pfwin {
namespace {

/// Why the core refused a placement, in the words the web client uses.
const char* PlacementReason(int code) {
  switch (code) {
    case PF_PLACE_OUT_OF_BOUNDS: return "outside the map";
    case PF_PLACE_NEEDS_LAND: return "needs solid ground";
    case PF_PLACE_NEEDS_WATER: return "needs water";
    case PF_PLACE_NEEDS_GROUND: return "needs ground to build on";
    case PF_PLACE_BLOCKED: return "blocked by forest, rock or wall";
    case PF_PLACE_NEEDS_SHORE:
      return "needs to sit on the shoreline, touching both water and coast";
    case PF_PLACE_TOO_NEAR_MINE:
      return "needs three tiles of clearance from a gold mine, or peasants "
             "cannot work it";
    case PF_PLACE_OFF_GRID:
      return "sits on a two-tile grid, so it cannot start on an odd tile";
    case PF_PLACE_TOO_NEAR_OIL:
      return "needs four tiles of clearance from oil";
    default: return "cannot stand there";
  }
}

/// Every tile of a square brush, for the paths that walk them one by one.
void SquareAround(int x, int y, int size, std::vector<int>& out) {
  const int r = (size - 1) / 2;
  for (int dy = -r; dy <= r; dy++) {
    for (int dx = -r; dx <= r; dx++) {
      out.push_back(x + dx);
      out.push_back(y + dy);
    }
  }
}

}  // namespace

Editor::Editor(pf_map* map) {
  for (auto& row : sym_owner_) std::fill(std::begin(row), std::end(row), -1);
  SetMap(map);
}

Editor::~Editor() {
  if (clipboard_) pf_clipboard_free(clipboard_);
}

void Editor::SetMap(pf_map* map) {
  map_ = map;
  selected_.clear();
  // The mask is sized to the map, so it cannot survive a change of map.
  ClearTerrainSelection();
  ClearProtection();
  last_refusal.clear();
  stroke_ = false;
  // The clipboard deliberately survives: a fragment is independent of the map it
  // came from, so copying out of one and pasting into the next is the point of
  // it being detached. Only the armed paste is cancelled.
  pasting_ = false;
  stamping_ = false;
  stamp_run_ = false;
  revision_ = clean_revision_ = 0;
  load_mark_++;
  if (map_) {
    pf_map_set_variation_policy(map_, variation_policy_);
    ApplyPlacementOption();
  }
}

Mode Editor::ModeOfTool(Tool tool) {
  switch (tool) {
    case Tool::kPaint: case Tool::kRect: case Tool::kShape: case Tool::kLasso: case Tool::kWand:
    case Tool::kMeasure:
      return Mode::kTerrain;
    case Tool::kWalkable: return Mode::kMovement;
    default: return Mode::kUnit;
  }
}

void Editor::SetMode(Mode mode) {
  mode_ = mode;
  stamping_ = false;
  if (ModeOfTool(tool_) != mode) {
    tool_ = mode == Mode::kTerrain    ? Tool::kPaint
            : mode == Mode::kMovement ? Tool::kWalkable
                                      : Tool::kSelect;
  }
  if (!IsTerrainSelectTool(tool_)) ClearTerrainSelection();
  // Leaving unit mode drops a selection that can no longer be acted on.
  if (mode != Mode::kUnit) ClearSelection();
}

void Editor::SetTool(Tool tool) {
  mode_ = ModeOfTool(tool);
  tool_ = tool;
  // Picking any tool, the brush included, is putting the stamp down.
  stamping_ = false;
  // The terrain rectangle belongs to the terrain-select tool. Leaving it drawn
  // implies it still applies, and Fill would then act on something the user
  // cannot see themselves editing. The ruler only reads the map, so measuring
  // a selection keeps it.
  if (!IsTerrainSelectTool(tool) && tool != Tool::kMeasure) ClearTerrainSelection();
}

Tool Editor::ToolAfterCancel() const {
  // Terrain's own other tool, not Tool::kSelect: that one belongs to unit mode,
  // and backing out of the brush must not move the user to the other half of the
  // editor.
  if (mode_ == Mode::kTerrain && (tool_ == Tool::kPaint || tool_ == Tool::kShape)) return Tool::kRect;
  return tool_;
}

int Editor::TerrainOfBrush() const {
  if (BrushIsCustom()) return PF_TERRAIN_GROUND_LIGHT;
  const int terrain = pf_brush_terrain(brush_index);
  // The palette holds one cell per terrain and a Light/Dark switch beside it, so
  // the dark drawing is reached from here rather than from a second cell.
  // Terrains with only one drawing answer with themselves.
  return DarkWanted() ? pf_terrain_other_shade(terrain) : terrain;
}

void Editor::SetBrush(int index) {
  if (index < 0 || index > pf_brush_count()) return;
  if (index == pf_brush_count()) { brush_index = index; return; }   // the custom cell
  const int terrain = pf_brush_terrain(index);
  const int twin = pf_terrain_other_shade(terrain);
  if (twin == terrain) { brush_index = index; return; }   // one drawing: no switch to set
  if (pf_brush_shade(index) < 0) {
    // A dark brush names the pair as much as the light one does; take the light
    // cell the palette shows and say so on the switch.
    for (int i = 0; i < pf_brush_count(); i++) {
      if (pf_brush_terrain(i) == twin) { brush_index = i; break; }
    }
    paint_dark = true;
    return;
  }
  brush_index = index;
  paint_dark = false;
}

std::string Editor::BrushName() const {
  if (BrushIsCustom()) {
    if (custom_tile < 0) return "No tile picked, so this brush paints nothing";
    // The number and nothing else. That this one brush does not fit its edges is
    // worth knowing once, which is what the tooltip on the cell is for.
    char line[32];
    snprintf(line, sizeof(line), "Tile 0x%04X", unsigned(custom_tile));
    return line;
  }
  const char* name = pf_terrain_name(TerrainOfBrush(),
                                     map_ ? pf_map_tileset(map_) : 0);
  return name ? name : "";
}

void Editor::SetVariationPolicy(int policy) {
  variation_policy_ = policy;
  if (map_) pf_map_set_variation_policy(map_, policy);
}

void Editor::ApplyPlacementOption() {
  if (!map_) return;
  // Both, because both are the map's now — the core enforces them on every way
  // of putting a unit down, including the one that never comes through this
  // file at all.
  pf_map_set_allow_illegal_placement(map_, allow_illegal_placement_ ? 1 : 0);
  pf_map_set_allow_stacked_units(map_, allow_stacked_units_ ? 1 : 0);
}

const std::vector<Editor::Option>& Editor::SavedOptions() {
  // The order is the order they were added, and nothing depends on it.
  static const std::vector<Option> kOptions = {
      // How you paint. Settings about the brush, not about any one map.
      {"Grid", 0, [](const Editor& e) { return int(e.show_grid); },
       [](Editor& e, int v) { e.show_grid = v != 0; }},
      // Floored at one tile, so a run always opens on a brush that covers a
      // tile even if the last one ended on the corner rung. The corner brush is
      // a deliberate reach for something smaller than the grid, and inheriting
      // it silently means the first stroke of a new map is a quarter the size
      // the pointer looks like it is.
      {"BrushSize", 1, [](const Editor& e) { return e.brush_size; },
       [](Editor& e, int v) { e.brush_size = v < 1 ? 1 : v; }},
      {"BrushShape", PF_BRUSH_SQUARE,
       [](const Editor& e) { return e.brush_shape; },
       [](Editor& e, int v) { e.brush_shape = v; }},
      {"MixShades", 0, [](const Editor& e) { return int(e.mix_shades); },
       [](Editor& e, int v) { e.mix_shades = v != 0; }},
      {"PaintDark", 0, [](const Editor& e) { return int(e.paint_dark); },
       [](Editor& e, int v) { e.paint_dark = v != 0; }},
      {"Variation", PF_VARIATION_PLAIN,
       [](const Editor& e) { return e.variation_policy(); },
       [](Editor& e, int v) { e.SetVariationPolicy(v); }},

      // What the terrain tools do to what is already there.
      {"FitEdges", 1, [](const Editor& e) { return int(e.auto_fit_edges); },
       [](Editor& e, int v) { e.auto_fit_edges = v != 0; }},
      {"FitPasted", 1, [](const Editor& e) { return int(e.fit_pasted_edges); },
       [](Editor& e, int v) { e.fit_pasted_edges = v != 0; }},
      {"KeepStranded", 0,
       [](const Editor& e) { return int(e.keep_stranded_units); },
       [](Editor& e, int v) { e.keep_stranded_units = v != 0; }},

      // The three escape hatches from the placement rules, and the marker.
      // Through the setters, which push each one down to the core.
      {"AllowIllegal", 0,
       [](const Editor& e) { return int(e.allow_illegal_placement()); },
       [](Editor& e, int v) { e.SetAllowIllegalPlacement(v != 0); }},
      {"AllowStacked", 0,
       [](const Editor& e) { return int(e.allow_stacked_units()); },
       [](Editor& e, int v) { e.SetAllowStackedUnits(v != 0); }},
      {"MarkSpecial", 0,
       [](const Editor& e) { return int(e.mark_special_units); },
       [](Editor& e, int v) { e.mark_special_units = v != 0; }},
      {"ShowActivity", 0,
       [](const Editor& e) { return int(e.show_activity); },
       [](Editor& e, int v) { e.show_activity = v != 0; }},

#ifdef PF_ENABLE_HD_ART
      // Which artwork the canvas draws, as the tile size it is cached at. Not
      // a tick: 0, 64 and 96 are off, 200% and 300%, and the number is what
      // the memory is spent on. Clamped on the way in, so a value from
      // another build cannot ask for a cache size nothing can make.
      {"HdArtTilePx", 0, [](const Editor& e) { return e.hd_art_tile_px; },
       [](Editor& e, int v) { e.hd_art_tile_px = Editor::ClampHdArtTilePx(v); }},
#endif

      // What the palette offers.
      {"ShowAllRaces", 0, [](const Editor& e) { return int(e.show_all_races); },
       [](Editor& e, int v) { e.show_all_races = v != 0; }},
      {"OfferUnusedUnits", 0,
       [](const Editor& e) { return int(e.offer_unused_units); },
       [](Editor& e, int v) { e.offer_unused_units = v != 0; }},

      // The brush's height (TER-20); 0 is linked, as high as it is wide.
      {"BrushHeight", 0, [](const Editor& e) { return e.brush_height; },
       [](Editor& e, int v) { e.brush_height = v < 0 ? 0 : v; }},
  };
  return kOptions;
}

int Editor::ToggleMirror(int flag) {
  mirrors = flag == PF_MIRROR_NONE ? PF_MIRROR_NONE : (mirrors ^ flag);
  // "None" means no copies at all, and a turn is a copy as much as a mirror is.
  if (flag == PF_MIRROR_NONE) sym_turns_ = 1;
  return mirrors;
}

bool Editor::SetSymmetryTurns(int turns) {
  if (turns != 1 && turns != 2 && turns != 4) return false;
  if (turns == 4 && map_ && pf_map_width(map_) != pf_map_height(map_)) {
    last_refusal =
        "Quarter turns need a square map: a turn makes a tall map wide, so most "
        "of every turned copy would fall off the map.";
    return false;
  }
  sym_turns_ = turns;
  last_refusal.clear();
  return true;
}

void Editor::SetSymmetryCentre(int x2, int y2) {
  if (x2 < 0 || y2 < 0) { sym_cx2_ = sym_cy2_ = -1; return; }
  sym_cx2_ = x2;
  sym_cy2_ = y2;
  if (map_) {
    sym_cx2_ = std::min(sym_cx2_, 2 * pf_map_width(map_));
    sym_cy2_ = std::min(sym_cy2_, 2 * pf_map_height(map_));
  }
}

void Editor::SymmetryCentre(int& x2, int& y2) const {
  const int w = map_ ? pf_map_width(map_) : 0, h = map_ ? pf_map_height(map_) : 0;
  x2 = SymmetryCentreIsDefault() ? w : sym_cx2_;
  y2 = SymmetryCentreIsDefault() ? h : sym_cy2_;
  SymmetryCentreFor(SymmetryGroupOps(), w, h, x2, y2);
}

std::vector<int> Editor::SymmetryGroupOps() const {
  const bool square = map_ && pf_map_width(map_) == pf_map_height(map_);
  return SymmetryGroup(mirrors, sym_turns_, square);
}

std::vector<int> Editor::SymmetryCopies() const {
  std::vector<int> out;
  for (int op : SymmetryGroupOps()) {
    if (op != kSymIdentity && SymmetryCopyOn(op)) out.push_back(op);
  }
  return out;
}

void Editor::SetSymmetryCopyOn(int op, bool on) {
  if (op <= kSymIdentity || op >= kSymOpCount) return;
  if (on) sym_copies_off_ &= ~(1u << op);
  else sym_copies_off_ |= 1u << op;
}

std::vector<int> Editor::PlayersInUse() const {
  std::vector<int> out;
  if (!map_) return out;
  for (int p = 0; p < 8; p++) {
    if (pf_map_owner(map_, p) != PF_OWNER_NOBODY) out.push_back(p);
  }
  return out;
}

int Editor::DefaultSymmetryOwner(int op, int owner) const {
  if (op == kSymIdentity || owner < 0 || owner >= 8) return owner;
  const std::vector<int> group = SymmetryGroupOps();
  const auto k = std::find(group.begin(), group.end(), op);
  if (k == group.end()) return owner;
  const std::vector<int> players = PlayersInUse();
  const auto at = std::find(players.begin(), players.end(), owner);
  if (at == players.end()) return owner;
  // The copy's place in the group, counted over the players in use: copy k of
  // n is the k-th next player, so a four-way map with four players gives each
  // quarter its own.
  const size_t i = size_t(at - players.begin()) + size_t(k - group.begin());
  return players[i % players.size()];
}

int Editor::SymmetryOwner(int op, int owner) const {
  if (op <= kSymIdentity || op >= kSymOpCount || owner < 0 || owner >= 8) return owner;
  const int set = sym_owner_[op][owner];
  return set >= 0 ? set : DefaultSymmetryOwner(op, owner);
}

void Editor::SetSymmetryOwner(int op, int owner, int becomes) {
  if (op <= kSymIdentity || op >= kSymOpCount || owner < 0 || owner >= 8) return;
  sym_owner_[op][owner] = becomes >= 0 && becomes < 8 ? becomes : -1;
}

bool Editor::SymmetryRect(int op, const TileRect& in, TileRect& out) const {
  if (!map_) return false;
  int cx2 = 0, cy2 = 0;
  SymmetryCentre(cx2, cy2);
  SymTransformRect(op, cx2, cy2, in.x, in.y, in.w, in.h, out.x, out.y, out.w, out.h);
  return out.x >= 0 && out.y >= 0 && out.x + out.w <= pf_map_width(map_) &&
         out.y + out.h <= pf_map_height(map_);
}

std::string Editor::SymmetrySettings() const {
  std::ostringstream o;
  o << "m=" << mirrors << ";t=" << sym_turns_ << ";c=" << sym_cx2_ << ","
    << sym_cy2_ << ";off=" << sym_copies_off_;
  for (int op = 1; op < kSymOpCount; op++) {
    bool any = false;
    for (int p = 0; p < 8; p++) any = any || sym_owner_[op][p] >= 0;
    if (!any) continue;
    o << ";o" << op << "=";
    for (int p = 0; p < 8; p++) o << (p ? "," : "") << sym_owner_[op][p];
  }
  return o.str();
}

void Editor::LoadSymmetrySettings(const std::string& text) {
  mirrors = PF_MIRROR_NONE;
  sym_turns_ = 1;
  sym_cx2_ = sym_cy2_ = -1;
  sym_copies_off_ = 0;
  for (auto& row : sym_owner_) std::fill(std::begin(row), std::end(row), -1);
  std::istringstream in(text);
  std::string part;
  while (std::getline(in, part, ';')) {
    const size_t eq = part.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = part.substr(0, eq), value = part.substr(eq + 1);
    int a = 0, b = 0;
    if (key == "m" && std::sscanf(value.c_str(), "%d", &a) == 1) mirrors = a & 15;
    else if (key == "t" && std::sscanf(value.c_str(), "%d", &a) == 1) {
      // Through the setter, so a quarter turn saved for a square map is not
      // brought back onto one that has since been resized.
      if (!SetSymmetryTurns(a)) sym_turns_ = a == 4 ? 2 : 1;
    } else if (key == "c" && std::sscanf(value.c_str(), "%d,%d", &a, &b) == 2) {
      SetSymmetryCentre(a, b);
    } else if (key == "off" && std::sscanf(value.c_str(), "%d", &a) == 1) {
      sym_copies_off_ = unsigned(a) & 0xFEu;
    } else if (key.size() == 2 && key[0] == 'o' && key[1] > '0' && key[1] < '8') {
      const int op = key[1] - '0';
      std::istringstream list(value);
      std::string v;
      for (int p = 0; p < 8 && std::getline(list, v, ','); p++) {
        if (std::sscanf(v.c_str(), "%d", &a) == 1) SetSymmetryOwner(op, p, a);
      }
    }
  }
  last_refusal.clear();
}

// --------------------------------------------------------------- undo/redo

void Editor::Checkpoint(const char* name) {
  if (grouping_ || !map_) return;
  pf_map_checkpoint(map_);
  pf_map_set_step_name(map_, name);
}

bool Editor::GoToHistory(int position) {
  if (!map_ || position == pf_map_history_position(map_)) return false;
  if (pf_map_history_goto(map_, position) != PF_OK) return false;
  AfterHistoryStep();
  return true;
}

std::string Editor::HistoryName(int step) const {
  if (!map_) return {};
  const int n = pf_map_history_name(map_, step, nullptr, 0);
  if (n <= 0) return n == 0 ? "Edit" : std::string();
  std::string name(size_t(n) + 1, '\0');
  pf_map_history_name(map_, step, name.data(), n + 1);
  name.resize(size_t(n));
  return name;
}

bool Editor::Undo() {
  if (!map_ || pf_map_undo(map_) != PF_OK) return false;
  AfterHistoryStep();
  return true;
}

bool Editor::Redo() {
  if (!map_ || pf_map_redo(map_) != PF_OK) return false;
  AfterHistoryStep();
  return true;
}

void Editor::AfterHistoryStep() {
  // The map's content was replaced wholesale, so anything derived from it is
  // stale: drop a selection that may no longer name the same units.
  ClearSelection();
  Bump();
  load_mark_++;
}

// ---------------------------------------------------------------- painting

void Editor::BeginStroke() {
  if (stroke_) return;
  // Any per-stroke value works; what matters is that one stroke keeps its
  // pattern instead of shimmering as the pointer passes back over itself.
  scatter_seed_ = scatter_seed_ * 1664525u + 1013904223u;
  if (!scatter_seed_) scatter_seed_ = 1;
  Checkpoint(tool_ == Tool::kWalkable ? "Paint Movement" : "Paint Terrain");
  // What is already stranded is grandfathered. Snapshot even when the option
  // currently allows keeping, so toggling it mid-stroke cannot widen the sweep.
  pre_stranded_ = StrandedNow();
  painted_ = {};
  painted_mask_.assign(size_t(pf_map_width(map_)) * size_t(pf_map_height(map_)), 0);
  // Taken once: protected tiles never change, and the mask is about what the
  // ground was when the stroke began, not what the stroke has made it.
  stroke_guard_ = tool_ == Tool::kWalkable ? Guard{} : TakeGuard(true);
  stroke_ = true;
}

void Editor::MarkPainted(int x, int y, int size) {
  if (!map_) return;
  const int half = size / 2;
  const int x0 = x - half, y0 = y - half;
  const int x1 = x + half, y1 = y + half;
  if (painted_.empty()) {
    painted_ = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
  } else {
    const int nx = std::min(painted_.x, x0), ny = std::min(painted_.y, y0);
    const int mx = std::max(painted_.x + painted_.w - 1, x1);
    const int my = std::max(painted_.y + painted_.h - 1, y1);
    painted_ = {nx, ny, mx - nx + 1, my - ny + 1};
  }

  // The same union again, kept separately: `painted_` belongs to a stroke, while
  // the canvas asks about whatever has happened since it last repainted.
  if (touched_.empty()) {
    touched_ = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
  } else {
    const int tx = std::min(touched_.x, x0), ty = std::min(touched_.y, y0);
    const int mx = std::max(touched_.x + touched_.w - 1, x1);
    const int my = std::max(touched_.y + touched_.h - 1, y1);
    touched_ = {tx, ty, mx - tx + 1, my - ty + 1};
  }

  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (painted_mask_.size() != size_t(w) * size_t(h)) {
    painted_mask_.assign(size_t(w) * size_t(h), 0);
  }
  for (int ty = std::max(0, y0); ty <= std::min(h - 1, y1); ty++) {
    for (int tx = std::max(0, x0); tx <= std::min(w - 1, x1); tx++) {
      painted_mask_[size_t(ty) * size_t(w) + size_t(tx)] = 1;
    }
  }
}

int Editor::ShadedTerrain(int terrain, int x, int y) const {
  // Mix is a third answer to "which drawing does this stroke lay", rather than
  // something that happens after the stroke has landed. Asking per tile is what
  // makes it one: no second pass to reach tiles the stroke did not cover, and no
  // re-picking of tiles it had already settled.
  //
  // Shift means nothing here: a mixture has no other shade to borrow.
  if (!mix_shades) return terrain;
  return pf_shade_at(terrain, x, y, kShadeSeed);
}

int Editor::StepBrushSize(int dir) {
  const int rungs = pf_brush_size_count();
  if (rungs <= 0 || dir == 0) return -1;
  // Where the current size sits, or the nearest rung below it if the size came
  // from somewhere that did not use the ladder.
  int at = 0;
  for (int i = 0; i < rungs; i++) {
    if (pf_brush_size(i) <= brush_size) at = i;
  }
  // The bottom rung is a corner rather than a tile, and the movement layer
  // holds one value per tile — so in that mode the ladder starts a rung higher
  // instead of offering a size that would round back up to one.
  const int floor = (mode_ == Mode::kMovement &&
                     pf_brush_size(0) == PF_BRUSH_SIZE_CORNER)
                        ? 1
                        : 0;
  const int next =
      std::max(floor, std::min(at + (dir > 0 ? 1 : -1), rungs - 1));
  const int size = pf_brush_size(next);
  if (size == brush_size) return -1;
  brush_size = size;
  Bump();
  return size;
}

bool Editor::SprayAt(int x, int y, int held_ms) {
  const double density = pf_spray_density(held_ms, pf_scatter_density());
  const bool ok = PaintBrushAt(x, y, density);
  if (ok && stroke_) KeepGuarded(stroke_guard_);
  return ok;
}

bool Editor::PaintAt(int x, int y) {
  const bool ok = PaintBrushAt(x, y, pf_scatter_density());
  // After each dab, so the next one is fitted against what really stays.
  if (ok && stroke_) KeepGuarded(stroke_guard_);
  return ok;
}

bool Editor::PaintCornerAt(int cx, int cy) {
  if (!map_) return false;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (cx < 0 || cy < 0 || cx > w || cy > h) return false;

  const int terrain = TerrainOfBrush();
  // The two brushes that have no corner to lay fall back to the tile the corner
  // belongs to, which is the smallest either of them can be. Refusing the click
  // instead would make the bottom rung look broken for a wall or a custom tile.
  //
  // A wall is a per-tile overlay; the custom brush writes one tile value
  // verbatim and fits nothing, so there is no corner grid for it to move.
  if (BrushIsCustom() || pf_terrain_wall_kind(terrain)) {
    return PaintAt(std::min(cx, w - 1), std::min(cy, h - 1));
  }
  // Raw painting writes tile values straight out, so it has no corner grid
  // either. One tile is as small as it goes.
  if (!auto_fit_edges) {
    return PaintAt(std::min(cx, w - 1), std::min(cy, h - 1));
  }

  const bool ok = PaintCornerTerrain(cx, cy, terrain);
  if (ok && stroke_) KeepGuarded(stroke_guard_);
  return ok;
}

bool Editor::PaintCornerTerrain(int cx, int cy, int terrain) {
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  // Copied in corner space, not tile space — see pf_symmetry_corners.
  std::vector<int> spots{cx, cy};
  int cx2 = 0, cy2 = 0;
  SymmetryCentre(cx2, cy2);
  for (int op : SymmetryCopies()) {
    int ox = 0, oy = 0;
    SymTransformCorner(op, cx2, cy2, cx, cy, ox, oy);
    bool seen = false;
    for (size_t i = 0; i + 1 < spots.size(); i += 2) {
      seen = seen || (spots[i] == ox && spots[i + 1] == oy);
    }
    if (!seen) { spots.push_back(ox); spots.push_back(oy); }
  }

  bool ok = false;
  for (size_t i = 0; i + 1 < spots.size(); i += 2) {
    const int sx = spots[i], sy = spots[i + 1];
    if (sx < 0 || sy < 0 || sx > w || sy > h) continue;
    // The corner is shared by up to four tiles and every one of them may be
    // re-chosen, so all four are marked: the stroke's stranded-unit pass and
    // the canvas both ask this what moved. Two 1x1 marks rather than one 2x2,
    // because MarkPainted takes a centre and a size and 2 has no centre.
    MarkPainted(std::max(0, sx - 1), std::max(0, sy - 1), 1);
    MarkPainted(std::min(w - 1, sx), std::min(h - 1, sy), 1);
    // Jumble lays the terrain it drew, not a mixture of it.
    if (pf_map_paint_corner(map_, sx, sy, terrain,
                            mix_shades && brush_shape != kShapeJumble ? kShadeSeed : 0u) == PF_OK) {
      ok = true;
    }
  }
  if (ok) Bump();
  return ok;
}

int Editor::EndStroke() {
  if (!stroke_) return 0;
  stroke_ = false;
  stroke_guard_ = {};
  painted_ = {};
  painted_mask_.clear();
  const int stranded = RemoveStrandedUnits();
  pf_map_rebuild_regions(map_);
  Bump();
  return stranded;
}

bool Editor::FillAt(int x, int y) {
  if (!map_) return false;
  if (!patch_terrains.empty()) return FillPatchesAt(x, y) > 0;
  const TileRect& box = terrain_selection_;
  int filled = 0;
  const std::vector<int> spots = SymmetryPoints(x, y);
  for (size_t i = 0; i + 1 < spots.size(); i += 2) {
    const int sx = spots[i], sy = spots[i + 1];
    if (!InBounds(sx, sy)) continue;
    const int n = pf_map_fill_terrain(map_, sx, sy, TerrainOfBrush(),
                                      box.x, box.y, box.w, box.h);
    if (n > 0) filled += n;
  }
  if (filled) Bump();
  return filled > 0;
}

int Editor::FillTerrainEverywhere(int x, int y) {
  if (!map_ || !InBounds(x, y)) return 0;
  // What was clicked, not what the brush lays: the bucket asks "this terrain",
  // and the tile under the pointer is how it is named.
  const int from = pf_tile_dominant_terrain(uint16_t(pf_map_tile_at(map_, x, y)));
  // Through the same bulk edit the Replace sheet runs, which already decides
  // what it would do before doing any of it and settles the boundary in several
  // passes. Its scope is the terrain selection or the map, so a shift-click
  // inside a rectangle stays inside it.
  const bool fresh_step = !grouping_;
  const int changed = ReplaceTerrain(from, TerrainOfBrush());
  // The same edit as Replace underneath, but the user asked for a fill.
  if (changed > 0 && fresh_step) pf_map_set_step_name(map_, "Fill Terrain");
  return changed;
}

// ------------------------------------------------------------- shape tools

const char* Editor::ShapeName(ShapeKind kind) {
  switch (kind) {
    case ShapeKind::kLine: return "Line";
    case ShapeKind::kRect: return "Rectangle";
    case ShapeKind::kRectFilled: return "Filled Rectangle";
    case ShapeKind::kEllipse: return "Ellipse";
    case ShapeKind::kEllipseFilled: return "Filled Ellipse";
    case ShapeKind::kContour: return "Contour";
    case ShapeKind::kContourFilled: return "Filled Contour";
    case ShapeKind::kPolygon: return "Polygon";
    case ShapeKind::kPolygonFilled: return "Filled Polygon";
  }
  return "Shape";
}

void Editor::ConstrainShape(ShapeKind kind, int x0, int y0, int& x1, int& y1) {
  const int dx = x1 - x0, dy = y1 - y0;
  const int ax = std::abs(dx), ay = std::abs(dy);
  const int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
  if (kind == ShapeKind::kLine) {
    // The nearest of the eight directions: tan(22.5 degrees) is about 0.414,
    // so a slope under 2 : 5 is level and one over 5 : 2 is upright.
    if (ay * 5 < ax * 2) {
      y1 = y0;
    } else if (ax * 5 < ay * 2) {
      x1 = x0;
    } else {
      // The diagonal as long as the pointer's longer reach, so the end is
      // never short of where the pointer went.
      const int m = std::max(ax, ay);
      x1 = x0 + sx * m, y1 = y0 + sy * m;
    }
    return;
  }
  // A square box: a square, or a circle for the ellipses.
  const int m = std::max(ax, ay);
  x1 = x0 + sx * m, y1 = y0 + sy * m;
}

std::vector<std::pair<int, int>> Editor::ShapeCells(ShapeKind kind, int x0, int y0, int x1, int y1) {
  std::vector<std::pair<int, int>> out;
  if (kind == ShapeKind::kLine) {
    // Bresenham: one tile a step along the longer axis, so a line has no gaps
    // and no doubled corners.
    const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, x = x0, y = y0;
    for (;;) {
      out.push_back({x, y});
      if (x == x1 && y == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) err += dy, x += sx;
      if (e2 <= dx) err += dx, y += sy;
    }
    return out;
  }
  const int bx0 = std::min(x0, x1), by0 = std::min(y0, y1);
  const int bx1 = std::max(x0, x1), by1 = std::max(y0, y1);
  const int w = bx1 - bx0 + 1, h = by1 - by0 + 1;
  // Which tiles of the box are inside the shape; the outlines are the inside
  // tiles with a side on the outside, so an outline is closed and one tile wide.
  std::vector<uint8_t> in(size_t(w) * size_t(h), 1);
  if (kind == ShapeKind::kEllipse || kind == ShapeKind::kEllipseFilled) {
    // The tiles whose middle is inside the ellipse the box holds (TER-35).
    const double rx = w / 2.0, ry = h / 2.0;
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        const double nx = (x + 0.5 - rx) / rx, ny = (y + 0.5 - ry) / ry;
        in[size_t(y) * size_t(w) + size_t(x)] = nx * nx + ny * ny <= 1.0 + 1e-9;
      }
    }
  }
  const bool filled = kind == ShapeKind::kRectFilled || kind == ShapeKind::kEllipseFilled;
  auto inside = [&](int x, int y) {
    return x >= 0 && y >= 0 && x < w && y < h && in[size_t(y) * size_t(w) + size_t(x)];
  };
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      if (!inside(x, y)) continue;
      if (!filled && inside(x - 1, y) && inside(x + 1, y) && inside(x, y - 1) && inside(x, y + 1)) continue;
      out.push_back({bx0 + x, by0 + y});
    }
  }
  return out;
}

std::vector<std::pair<int, int>> Editor::ShapeFootprint(ShapeKind kind, int x0, int y0, int x1, int y1,
                                                        bool copies) const {
  std::vector<std::pair<int, int>> out;
  if (!map_) return out;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  // The brush laid on each tile of a line or an outline. The corner rung is a
  // tile here: a shape is made of tiles. The bucket and the spray have no
  // footprint to lay along a line, so they lay their square and their disc.
  std::vector<std::pair<int, int>> stamp{{0, 0}};
  const bool filled = kind == ShapeKind::kRectFilled || kind == ShapeKind::kEllipseFilled;
  if (!filled && (BrushWidth() > 1 || BrushHeight() > 1)) {
    stamp = BrushOffsets(brush_shape == PF_BRUSH_CIRCLE || brush_shape == PF_BRUSH_SCATTER ? PF_BRUSH_CIRCLE
                                                                                         : PF_BRUSH_SQUARE);
  }
  std::vector<uint8_t> mask(size_t(w) * size_t(h), 0);
  auto mark = [&](int x, int y) {
    if (x >= 0 && y >= 0 && x < w && y < h) mask[size_t(y) * size_t(w) + size_t(x)] = 1;
  };
  for (const auto& [cx, cy] : ShapeCells(kind, x0, y0, x1, y1)) {
    for (const auto& [dx, dy] : stamp) {
      const int x = cx + dx, y = cy + dy;
      if (x < 0 || y < 0 || x >= w || y >= h) continue;
      if (!copies) {
        mark(x, y);
        continue;
      }
      const std::vector<int> spots = SymmetryPoints(x, y);
      for (size_t j = 0; j + 1 < spots.size(); j += 2) mark(spots[j], spots[j + 1]);
    }
  }
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (mask[size_t(y) * size_t(w) + size_t(x)]) out.push_back({x, y});
  return out;
}

Editor::ShapeResult Editor::PaintShape(ShapeKind kind, int x0, int y0, int x1, int y1) {
  if (!map_ || stroke_) return {};
  return PaintCells(ShapeName(kind), ShapeFootprint(kind, x0, y0, x1, y1, true));
}

Editor::ShapeResult Editor::PaintCells(const char* name, const std::vector<std::pair<int, int>>& tiles) {
  ShapeResult r;
  if (!map_ || stroke_) return r;
  if (BrushIsCustom() && custom_tile < 0) return r;
  if (tiles.empty()) return r;
  BeginStroke();
  pf_map_set_step_name(map_, name);
  // Tile by tile, so the corner model fits the edges round the shape as a
  // stroke's would; the footprint already holds the brush and the copies.
  for (const auto& [x, y] : tiles) {
    if (BrushIsCustom()) {
      MarkPainted(x, y, 1);
      if (pf_map_set_tile(map_, x, y, custom_tile) == PF_OK) r.painted++;
    } else if (PaintOne(x, y, 1)) {
      r.painted++;
    }
  }
  KeepGuarded(stroke_guard_);
  if (r.painted) Bump();
  r.stranded = EndStroke();
  return r;
}

std::vector<int> Editor::BrushPoints(int x, int y, int shape, double density) {
  // The two cases the core has no points for, taken before brush_size is squared
  // into a buffer size.
  if (!BrushLinked() && BrushHeight() != BrushWidth()) {
    // Not the core's brush: a box or a disc of its own, scattered here.
    std::vector<int> points;
    for (const auto& [dx, dy] : BrushOffsets(shape)) {
      if (shape == PF_BRUSH_SCATTER) {
        scatter_seed_ ^= scatter_seed_ << 13, scatter_seed_ ^= scatter_seed_ >> 17, scatter_seed_ ^= scatter_seed_ << 5;
        if (double(scatter_seed_) / 4294967296.0 >= density) continue;
      }
      points.push_back(x + dx);
      points.push_back(y + dy);
    }
    return points;
  }
  if (brush_size <= 1 || shape == PF_BRUSH_SQUARE) return {};

  // Sized for the whole square in one go rather than by a dry run for the count.
  // A dry run advances the scatter seed, so the real call would draw a different
  // set — and fewer points than the buffer was sized for leaves its tail reading
  // as tile (0,0), which is a corner of the map, not a gap.
  std::vector<int> points(size_t(brush_size) * size_t(brush_size) * 2);
  const int n = pf_brush_points(x, y, brush_size, shape, float(density),
                                &scatter_seed_, points.data(),
                                int(points.size()));
  points.resize(size_t(n) * 2);
  return points;
}

int Editor::MovementBrushSize() const {
  return BrushIsCorner() ? 1 : brush_size;
}

bool Editor::PickMovement(int x, int y) {
  if (!map_ || !InBounds(x, y)) return false;
  const int value = pf_map_movement_at(map_, x, y);
  if (value < 0) return false;
  movement_value = value;
  // A value was adopted, so the brush lays that value rather than whatever
  // each tile's terrain implies.
  movement_from_terrain = false;
  return true;
}

int Editor::MovementClassIndex() const {
  for (int i = 0; i < pf_movement_class_count(); i++) {
    if (pf_movement_class_value(i) == movement_value) return i;
  }
  return -1;
}

int Editor::MovementBrushValue() const {
  return movement_from_terrain ? -1 : movement_value;
}

int Editor::PaintMovementAt(int x, int y) {
  if (!map_ || !InBounds(x, y)) return 0;
  const int want = MovementBrushValue();

  // The same brush the terrain tools use, so size, shape and the mirrors mean
  // one thing across the editor. The bucket has nothing to flood here: what it
  // would follow is the terrain, and this layer is the one that disagrees with
  // the terrain on purpose.
  const int shape = brush_shape >= kShapeFill ? PF_BRUSH_SQUARE : brush_shape;
  std::vector<int> points = BrushPoints(x, y, shape, pf_scatter_density());
  // The corner rung marks an intersection rather than a tile, and this layer is
  // one value per tile — so the smallest movement brush is a tile.
  if (points.empty()) SquareAround(x, y, MovementBrushSize(), points);

  int changed = 0;
  for (size_t i = 0; i + 1 < points.size(); i += 2) {
    const std::vector<int> spots = SymmetryPoints(points[i], points[i + 1]);
    for (size_t j = 0; j + 1 < spots.size(); j += 2) {
      const int tx = spots[j], ty = spots[j + 1];
      if (!InBounds(tx, ty)) continue;
      // -1 is the palette's "put it back": each tile takes what the tile drawn
      // there implies, which is what makes an override removable by hand.
      const int value =
          want >= 0 ? want : pf_tile_movement(pf_map_tile_at(map_, tx, ty));
      if (value < 0 || pf_map_movement_at(map_, tx, ty) == value || Protected(tx, ty)) continue;
      if (pf_map_set_movement(map_, tx, ty, value) != PF_OK) continue;
      // Say which tiles moved, so the canvas recomposes those rather than the
      // whole visible region. Without it every dab of a 17-tile brush redrew
      // the view, overlay and all.
      MarkPainted(tx, ty, 1);
      changed++;
    }
  }
  if (changed) Bump();
  return changed;
}

bool Editor::PaintBrushAt(int x, int y, double density) {
  if (!map_ || !InBounds(x, y)) return false;

  // The bucket is its own operation: it decides what it covers from the map
  // rather than from a brush footprint.
  if (brush_shape == kShapeFill && !BrushIsCustom()) return FillAt(x, y);
  if (brush_shape == kShapeJumble && !BrushIsCustom()) return JumbleAt(x, y);

  // The custom brush writes one tile value and fits nothing around it, because
  // the whole reason to reach for it is that the corner model would have chosen
  // something else.
  if (BrushIsCustom()) {
    if (custom_tile < 0) return false;
    const int shape = brush_shape >= kShapeFill ? PF_BRUSH_SQUARE : brush_shape;
    std::vector<int> points = BrushPoints(x, y, shape, density);
    if (points.empty()) SquareAround(x, y, brush_size, points);
    bool wrote = false;
    for (size_t i = 0; i + 1 < points.size(); i += 2) {
      const std::vector<int> spots = SymmetryPoints(points[i], points[i + 1]);
      for (size_t j = 0; j + 1 < spots.size(); j += 2) {
        if (InBounds(spots[j], spots[j + 1]) &&
            pf_map_set_tile(map_, spots[j], spots[j + 1], custom_tile) == PF_OK) {
          wrote = true;
        }
      }
    }
    if (wrote) Bump();
    return wrote;
  }

  bool ok = false;
  const std::vector<int> points = BrushPoints(x, y, brush_shape, density);
  if (!points.empty()) {
    // Each point of the brush is mirrored on its own, so a scattered brush
    // scatters symmetrically rather than reflecting one blob.
    for (size_t i = 0; i + 1 < points.size(); i += 2) {
      const std::vector<int> spots = SymmetryPoints(points[i], points[i + 1]);
      for (size_t j = 0; j + 1 < spots.size(); j += 2) {
        ok = PaintOne(spots[j], spots[j + 1], 1) || ok;
      }
    }
  } else {
    // A square brush is the core's own footprint: one call covers it.
    const std::vector<int> spots = SymmetryPoints(x, y);
    for (size_t j = 0; j + 1 < spots.size(); j += 2) {
      ok = PaintOne(spots[j], spots[j + 1], brush_size) || ok;
    }
  }
  if (ok) Bump();
  return ok;
}

bool Editor::PaintOne(int x, int y, int size) {
  return PaintOneTerrain(x, y, size, TerrainOfBrush());
}

bool Editor::PaintOneTerrain(int x, int y, int size, int terrain) {
  if (!InBounds(x, y)) return false;
  MarkPainted(x, y, size);
  // Which wall a terrain means is the core's answer, and it is already in the
  // numbering pf_map_paint_wall takes.
  if (const int kind = pf_terrain_wall_kind(terrain)) {
    return pf_map_paint_wall(map_, x, y, kind, size) == PF_OK;
  }
  // Mixing is the core's, per corner of the footprint: a brush is up to 32 tiles
  // a side, and one shade decided here would paint that whole square flat.
  //
  // Raw painting lays a tile value verbatim and fits nothing, so there is no
  // corner grid for a mixture to vary.
  if (auto_fit_edges) {
    return pf_map_paint_terrain_mixed(map_, x, y, terrain, size,
                                      mix_shades ? kShadeSeed : 0u) == PF_OK;
  }
  return (auto_fit_edges
              ? pf_map_paint_terrain(map_, x, y, terrain, size)
              : pf_map_paint_terrain_raw(map_, x, y, terrain, size)) == PF_OK;
}

std::set<int> Editor::StrandedNow() const {
  std::set<int> out;
  if (!map_) return out;
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) continue;
    if (pf_map_placement_check(map_, u.x, u.y, u.type) != PF_PLACE_OK) {
      out.insert(i);
    }
  }
  return out;
}

int Editor::RemoveStrandedUnits() {
  if (keep_stranded_units || !map_) return 0;
  // Only units this stroke stranded. Real maps carry units our placement rule
  // would refuse, and a whole-map sweep here once deleted every base on a map
  // because a five-tile stroke was painted somewhere else. Comparing by index is
  // sound because nothing inside a stroke adds or removes units.
  std::vector<int> doomed;
  for (int i : StrandedNow()) {
    if (pre_stranded_.find(i) == pre_stranded_.end()) doomed.push_back(i);
  }
  // Back to front: removal renumbers everything after it.
  for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
    pf_map_remove_unit(map_, *it);
    selected_.erase(*it);
  }
  if (!doomed.empty()) Bump();
  return int(doomed.size());
}

bool Editor::PickBrush(int x, int y) {
  if (!map_ || !InBounds(x, y)) return false;
  const uint16_t tile = uint16_t(pf_map_tile_at(map_, x, y));
  const int terrain = pf_tile_dominant_terrain(tile);
  for (int i = 0; i < pf_brush_count(); i++) {
    // Through SetBrush, so picking up a dark tile comes back as its terrain with
    // the shade switch thrown rather than as a brush the palette hides.
    if (pf_brush_terrain(i) == terrain) { SetBrush(i); return true; }
  }
  // Nothing in the brush list lays this. The custom brush lays any tile at all,
  // so point it here rather than picking nothing and saying nothing.
  custom_tile = tile;
  brush_index = pf_brush_count();
  return true;
}

bool Editor::InBounds(int x, int y) const {
  return map_ && x >= 0 && y >= 0 &&
         x < pf_map_width(map_) && y < pf_map_height(map_);
}

std::vector<Editor::SymSpot> Editor::SymmetrySpots(int x, int y, int w, int h) const {
  std::vector<SymSpot> out{{x, y, kSymIdentity}};
  for (int op : SymmetryCopies()) {
    TileRect at;
    if (!SymmetryRect(op, {x, y, w, h}, at)) continue;
    // A point on an axis is its own copy, and doing an edit twice in one place
    // is at best wasted and at worst a stacked unit.
    bool seen = false;
    for (const SymSpot& s : out) seen = seen || (s.x == at.x && s.y == at.y);
    if (!seen) out.push_back({at.x, at.y, op});
  }
  return out;
}

std::vector<int> Editor::SymmetryPoints(int x, int y, int w, int h) const {
  std::vector<int> out;
  for (const SymSpot& s : SymmetrySpots(x, y, w, h)) {
    out.push_back(s.x);
    out.push_back(s.y);
  }
  return out;
}

int Editor::SymmetryTwin(const pf_unit& u, int op) const {
  if (!map_) return -1;
  int fw = 1, fh = 1;
  pf_map_unit_footprint(map_, u.type, &fw, &fh);
  TileRect at;
  if (!SymmetryRect(op, {u.x, u.y, fw, fh}, at)) return -1;
  if (at.x == u.x && at.y == u.y) return -1;
  const int other = pf_unit_counterpart(u.type);
  for (int i = 0, n = pf_map_unit_count(map_); i < n; i++) {
    pf_unit t{};
    if (pf_map_unit(map_, i, &t) != PF_OK || t.x != at.x || t.y != at.y) continue;
    if (t.type == u.type || t.type == other) return i;
  }
  return -1;
}

std::vector<std::pair<int, int>> Editor::SymmetryTwins(const std::vector<int>& units) const {
  std::vector<std::pair<int, int>> out;  // (index, op)
  const std::vector<int> copies = SymmetryCopies();
  if (copies.empty()) return out;
  std::set<int> taken(units.begin(), units.end());
  for (int i : units) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) continue;
    for (int op : copies) {
      const int t = SymmetryTwin(u, op);
      if (t >= 0 && taken.insert(t).second) out.push_back({t, op});
    }
  }
  return out;
}

// ---------------------------------------------------------------- selection

int Editor::SelectedUnit() const {
  return selected_.size() == 1 ? *selected_.begin() : -1;
}

int Editor::SelectAt(int x, int y, bool additive) {
  const int index = map_ ? pf_map_unit_at(map_, x, y) : -1;
  if (index < 0) {
    if (!additive) selected_.clear();
    return -1;
  }
  if (additive) {
    if (!selected_.erase(index)) selected_.insert(index);
  } else {
    selected_.clear();
    selected_.insert(index);
  }
  return index;
}

int Editor::SelectInRect(const TileRect& rect, bool additive) {
  if (!additive) selected_.clear();
  if (!map_ || rect.empty()) return int(selected_.size());
  const int x1 = rect.x + rect.w, y1 = rect.y + rect.h;
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) continue;
    int fw = 1, fh = 1;
    pf_map_unit_footprint(map_, u.type, &fw, &fh);
    const bool apart = u.x + fw <= rect.x || x1 <= u.x ||
                       u.y + fh <= rect.y || y1 <= u.y;
    if (!apart) selected_.insert(i);
  }
  return int(selected_.size());
}

int Editor::SelectAll() {
  selected_.clear();
  const int count = map_ ? pf_map_unit_count(map_) : 0;
  for (int i = 0; i < count; i++) selected_.insert(i);
  return count;
}

int Editor::InvertSelection() {
  std::set<int> was;
  was.swap(selected_);
  const int count = map_ ? pf_map_unit_count(map_) : 0;
  for (int i = 0; i < count; i++) {
    if (!was.count(i)) selected_.insert(i);
  }
  return int(selected_.size());
}

int Editor::SelectGroup(int group, bool additive) {
  if (!additive) selected_.clear();
  const int count = map_ ? pf_map_unit_count(map_) : 0;
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK && pf_unit_in_group(u.type, group)) {
      selected_.insert(i);
    }
  }
  return int(selected_.size());
}

int Editor::SelectOwner(int owner, bool additive) {
  if (!additive) selected_.clear();
  const int count = map_ ? pf_map_unit_count(map_) : 0;
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK && u.owner == owner) selected_.insert(i);
  }
  return int(selected_.size());
}

int Editor::SelectSameType() {
  // The set of selected types rather than the first one, so selecting a farm and
  // a barracks and asking for more finds both kinds.
  std::set<int> types;
  for (int i : selected_) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK) types.insert(u.type);
  }
  if (types.empty()) return 0;
  selected_.clear();
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK && types.count(u.type)) selected_.insert(i);
  }
  return int(selected_.size());
}

int Editor::SelectSameOwner() {
  std::set<int> owners;
  for (int i : selected_) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK) owners.insert(u.owner);
  }
  if (owners.empty()) return 0;
  selected_.clear();
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK && owners.count(u.owner)) selected_.insert(i);
  }
  return int(selected_.size());
}

TileRect Editor::SelectionBounds() const {
  TileRect box;
  if (!map_ || selected_.empty()) return box;
  int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
  for (int i : selected_) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) continue;
    int fw = 1, fh = 1;
    pf_map_unit_footprint(map_, u.type, &fw, &fh);
    x0 = std::min(x0, int(u.x));
    y0 = std::min(y0, int(u.y));
    x1 = std::max(x1, u.x + fw);
    y1 = std::max(y1, u.y + fh);
  }
  if (x1 <= x0) return box;
  box = {x0, y0, x1 - x0, y1 - y0};
  return box;
}

// ---------------------------------------------------------------- clipboard

/// Which rectangle "copy" means, given what the user has selected.
///
/// An explicit rectangle wins, then the terrain rectangle, then the bounds of
/// the unit selection — the same order the web client uses.
TileRect Editor::CopyBounds(const TileRect& rect) const {
  if (!rect.empty()) return rect;
  if (!terrain_selection_.empty()) return terrain_selection_;
  return SelectionBounds();
}

/// The fragment's holes, in the fragment's own coordinates, or empty when it has
/// none.
///
/// Only the terrain selection has a shape: an explicit rectangle is one by
/// definition, and a unit selection's bounding box is not a claim about the
/// tiles inside it.
std::vector<uint8_t> Editor::CopyMaskFor(const TileRect& box,
                                         const TileRect& explicit_rect) const {
  if (!explicit_rect.empty() || box.empty()) return {};
  if (terrain_selection_.empty() || TerrainSelectionIsRect()) return {};
  std::vector<uint8_t> mask(size_t(box.w) * size_t(box.h), 0);
  for (int y = 0; y < box.h; y++) {
    for (int x = 0; x < box.w; x++) {
      mask[size_t(y) * size_t(box.w) + size_t(x)] =
          TerrainSelected(box.x + x, box.y + y) ? 1 : 0;
    }
  }
  return mask;
}

int Editor::Copy(Grab what, const TileRect& rect) {
  if (!map_) return -1;
  const TileRect box = CopyBounds(rect);
  if (box.empty()) {
    last_refusal = "nothing is selected to copy";
    return -1;
  }
  // One or the other. By mode unless the caller was explicit, because which half
  // of the editor you are in is the same answer as which half of the map you
  // meant — and a fragment carrying both repaints ground the user did not want.
  if (what == Grab::kByMode) {
    what = mode_ == Mode::kTerrain ? Grab::kTerrain : Grab::kUnits;
  }
  const int want_terrain = what == Grab::kTerrain ? 1 : 0;
  // Shift and alt build selections that are not rectangles, and a copy that only
  // knew the bounding box came back with everything between two separately
  // picked squares. When the selection is a plain rectangle there is nothing to
  // say, and the fragment travels solid.
  const std::vector<uint8_t> holes = CopyMaskFor(box, rect);
  pf_clipboard* clip = pf_clipboard_copy_masked(
      map_, box.x, box.y, box.w, box.h, holes.empty() ? nullptr : holes.data(),
      want_terrain, want_terrain ? 0 : 1);
  if (!clip) {
    last_refusal = "that rectangle is not inside the map";
    return -1;
  }
  if (clipboard_) pf_clipboard_free(clipboard_);
  clipboard_ = clip;
  clipboard_revision_++;
  last_refusal.clear();
  return pf_clipboard_unit_count(clipboard_);
}

int Editor::Cut(const TileRect& rect) {
  if (!map_) return -1;
  const TileRect box = CopyBounds(rect);
  const int captured = Copy(Grab::kUnits, box);
  if (captured < 0) return -1;
  // Cut removes exactly what was captured, which means the units inside the
  // rectangle — not whatever happened to be selected before.
  SelectInRect(box, false);
  if (!selected_.empty()) DeleteSelected();
  return captured;
}

bool Editor::ClipboardHasTerrain() const {
  return clipboard_ && pf_clipboard_has_terrain(clipboard_) != 0;
}

TileRect Editor::ClipboardBounds() const {
  if (!clipboard_) return {};
  return {0, 0, pf_clipboard_width(clipboard_), pf_clipboard_height(clipboard_)};
}

int Editor::PasteAt(int x, int y) {
  if (!map_ || !clipboard_) {
    last_refusal = "there is nothing to paste";
    return -1;
  }
  const int fw = pf_clipboard_width(clipboard_), fh = pf_clipboard_height(clipboard_);
  const bool fits = x >= 0 && y >= 0 && x + fw <= pf_map_width(map_) &&
                    y + fh <= pf_map_height(map_);
  Checkpoint("Paste");
  const Guard guard = TakeGuard(false);
  // The copies first and the source last, so where they overlap the source
  // is what stays: it is the one the user aimed.
  sym_refused_ = 0;
  if (fits) {
    for (int op : SymmetryCopies()) {
      TileRect at;
      if (!SymmetryRect(op, {x, y, fw, fh}, at)) continue;
      pf_clipboard* copy = pf_clipboard_clone(clipboard_);
      if (!copy) continue;
      bool flip = false;
      int turns = 0;
      SymClipboardSteps(op, flip, turns);
      if (flip) pf_clipboard_flip(copy);
      if (turns) pf_clipboard_rotate(copy, turns);
      for (int i = 0, n = pf_clipboard_unit_count(copy); i < n; i++) {
        pf_unit u{};
        if (pf_clipboard_unit(copy, i, &u) != PF_OK) continue;
        const int owner = SymmetryOwner(op, u.owner);
        if (owner != u.owner) {
          pf_clipboard_set_unit(copy, i, CounterpartFor(u.type, owner), owner);
        }
      }
      const int carried = pf_clipboard_unit_count(copy);
      const int got = pf_map_paste_ex(map_, copy, at.x, at.y, fit_pasted_edges ? 1 : 0);
      if (got >= 0) sym_refused_ += carried - got;
      pf_clipboard_free(copy);
    }
  }
  const int placed =
      pf_map_paste_ex(map_, clipboard_, x, y, fit_pasted_edges ? 1 : 0);
  if (placed < 0) {
    last_refusal = "the fragment does not fit there";
    return -1;
  }
  KeepGuarded(guard);
  // A paste is a terrain edit like any other, so the regions it joined or split
  // have to be relabelled before anything reads them.
  pf_map_rebuild_regions(map_);
  ClearSelection();
  pasting_ = false;
  last_refusal.clear();
  Bump();
  return placed;
}

// Each bumps the revision: a preview that rasterised the fragment is now
// showing the shape it used to be.

int Editor::RetargetClipboard(int owner) {
  if (!clipboard_ || !pf_player_is_supported(owner)) return 0;
  int changed = 0;
  for (int i = 0, n = pf_clipboard_unit_count(clipboard_); i < n; i++) {
    pf_unit unit{};
    if (pf_clipboard_unit(clipboard_, i, &unit) != PF_OK) continue;
    // The position-free half of the rule. TypeForOwner's terrain check needs
    // to know which tile the unit lands on, and a fragment under the pointer
    // has not answered that yet — the same reason RetargetPlacingType asks
    // only CounterpartFor.
    const int becomes = CounterpartFor(unit.type, owner);
    if (becomes == unit.type && unit.owner == owner) continue;
    if (pf_clipboard_set_unit(clipboard_, i, becomes, owner) == PF_OK) changed++;
  }
  if (changed) clipboard_revision_++;
  return changed;
}

bool Editor::FlipClipboard() {
  if (!clipboard_ || pf_clipboard_flip(clipboard_) != PF_OK) return false;
  clipboard_revision_++;
  return true;
}

bool Editor::MirrorClipboard() {
  if (!clipboard_ || pf_clipboard_mirror(clipboard_) != PF_OK) return false;
  clipboard_revision_++;
  return true;
}

bool Editor::RotateClipboard(int quarter_turns) {
  if (!clipboard_ || pf_clipboard_rotate(clipboard_, quarter_turns) != PF_OK) {
    return false;
  }
  clipboard_revision_++;
  return true;
}

// -------------------------------------------------------------------- units

std::string Editor::PlacementRefusal(int x, int y, int type,
                                     const std::vector<int>& ignore) const {
  if (!map_) return "there is no map open";
  // The whole question, asked once. Stacking and the edge rule used to be worked
  // out here, which meant paste — which happens inside the core — did not know
  // about them and dropped units on top of units.
  const int why = pf_map_placement_check_ex(
      map_, x, y, type, ignore.empty() ? nullptr : ignore.data(), int(ignore.size()));
  if (why == PF_PLACE_OK) return {};

  // The game's own sentence where it has one, which is how a localised install
  // gets a localised refusal. Used whole rather than joined to the unit's name:
  // these are complete sentences aimed at the person, not fragments that take a
  // subject. It only answers for three of the codes — for the rest it says "You
  // cannot build there." however the placement was wrong, and the lines below
  // say which.
  char said[160] = {};
  if (pf_placement_message(why, said, int(sizeof(said))) > 0 && said[0]) {
    return said;
  }

  // Two of the codes are about the map's other contents rather than about this
  // unit, so naming the unit would read oddly: it is not the footman that is on
  // the edge, it is where you pointed.
  if (why == PF_PLACE_OUT_OF_BOUNDS) return "that is outside the map";
  if (why == PF_PLACE_OCCUPIED) return "another unit is already there";
  const char* name = pf_unit_name(type);
  return std::string(name ? name : "that") + " " + PlacementReason(why);
}

bool Editor::PasteWouldPlace(int x, int y, int type) const {
  if (!map_) return false;
  return pf_map_placement_check_ex(map_, x, y, type, nullptr, 0) == PF_PLACE_OK;
}

void Editor::PlaceOrigin(int x, int y, int type, int& ox, int& oy) const {
  // A 1x1 unit is placed where you point. Anything bigger centres under the
  // cursor, snapped to whole tiles, so aiming a keep is not arithmetic.
  int fw = 1, fh = 1;
  pf_map_unit_footprint(map_, type, &fw, &fh);
  ox = x - ((fw - 1) >> 1);
  oy = y - ((fh - 1) >> 1);
  // Ships and flying units go on a two-tile grid, and oil on the same one a
  // tile off it, which is where the game's editor puts every one of them.
  // Snapped rather than refused: the tiles between are not a placement to
  // explain, they are half a tile of pointer travel, and a ghost that jumps two
  // at a time says the rule by moving.
  const int step = pf_unit_placement_step(type);
  const int phase = pf_unit_placement_phase(type);
  if (step > 1) {
    ox -= (((ox - phase) % step) + step) % step;
    oy -= (((oy - phase) % step) + step) % step;
  }
}

std::string Editor::PlaceStepName() const {
  const char* unit = pf_unit_name(placing_type);
  return unit && *unit ? std::string("Place ") + unit : std::string("Place Unit");
}

int Editor::PlaceUnit(int x, int y) {
  int fw = 1, fh = 1;
  pf_map_unit_footprint(map_, placing_type, &fw, &fh);
  const std::vector<SymSpot> spots = SymmetrySpots(x, y, fw, fh);
  int first = -1;
  sym_refused_ = 0;
  if (spots.size() <= 1) {
    first = PlaceOneUnit(x, y);
  } else {
    // A mirrored placement is one action, so one undo step. Restored rather than
    // cleared, because a placement drag has already switched grouping on for the
    // whole run and clearing it here would cost an undo step per tile.
    const bool was_grouping = grouping_;
    Checkpoint(PlaceStepName().c_str());
    grouping_ = true;
    first = PlaceOneUnit(x, y);
    const std::string said = last_refusal;
    // Each copy is checked as the source was and skipped alone when it cannot
    // stand: a copy in the sea is no reason to refuse the unit on land.
    const int forced = pf_unit_default_owner(placing_type);
    const int base_owner = forced >= 0 ? forced : placing_owner;
    for (size_t i = 1; i < spots.size(); i++) {
      const int owner = forced >= 0 ? forced : SymmetryOwner(spots[i].op, base_owner);
      const int type = TypeForOwner(placing_type, owner, spots[i].x, spots[i].y);
      if (PlaceOneUnit(spots[i].x, spots[i].y, type, owner) < 0) sym_refused_++;
    }
    last_refusal = said;
    grouping_ = was_grouping;
  }
  if (placing_run_) {
    if (first >= 0) run_placed_++; else run_refused_++;
    // From the first unit that actually lands, the rest of the drag joins its
    // checkpoint — so a drag that places nothing costs no undo step, the same
    // rule the bulk edits follow.
    grouping_ = run_placed_ > 0;
  }
  return first;
}

void Editor::BeginPlacementRun() {
  if (placing_run_) return;
  placing_run_ = true;
  run_placed_ = 0;
  run_refused_ = 0;
}

int Editor::EndPlacementRun() {
  if (!placing_run_) return 0;
  placing_run_ = false;
  grouping_ = false;
  return run_placed_;
}

bool Editor::LeavePlacement() {
  if (mode_ != Mode::kUnit || tool_ != Tool::kPlace) return false;
  // Ended rather than abandoned: the units a drag already laid keep the undo
  // step they were grouped into.
  EndPlacementRun();
  SetTool(Tool::kSelect);
  return true;
}

int Editor::PlaceOneUnit(int x, int y, int type, int owner) {
  if (type < 0) type = placing_type;
  const std::string refusal = PlacementRefusal(x, y, type);
  if (!refusal.empty()) { last_refusal = refusal; return -1; }
  last_refusal.clear();
  Checkpoint(PlaceStepName().c_str());
  // A resource placed with nothing in it is useless, so it starts at whatever
  // the shipped maps most often carry. Which amount, and which of gold and oil
  // this even is, is the core's to say.
  const int value = pf_unit_default_value(type);
  // Scenery belongs to nobody whoever is selected in the palette: a gold mine
  // owned by red is a mistake, and every shipped one is neutral.
  const int forced = pf_unit_default_owner(type);
  if (owner < 0) owner = forced >= 0 ? forced : placing_owner;
  const int index = pf_map_add_unit(map_, x, y, type, owner, value);
  // Placing is not selecting, and it drops whatever was selected: otherwise the
  // next drag moves units you had stopped thinking about.
  if (index >= 0) { ClearSelection(); Bump(); }
  return index;
}

bool Editor::MoveSelectionBy(int dx, int dy, bool checkpoint) {
  if (!map_ || selected_.empty()) return false;
  const std::vector<int> moving(selected_.begin(), selected_.end());
  // The twins at each copy move the way the copy turns the move. They are
  // found by where they stand now, so a drag made of many small moves keeps
  // finding them.
  const std::vector<std::pair<int, int>> twins = SymmetryTwins(moving);
  std::vector<int> ignore = moving;
  for (const auto& t : twins) ignore.push_back(t.first);
  // All or nothing: the whole selection keeps its shape or nothing moves.
  for (int i : moving) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) return false;
    const std::string refusal = PlacementRefusal(u.x + dx, u.y + dy, u.type, ignore);
    if (!refusal.empty()) { last_refusal = refusal; return false; }
  }
  last_refusal.clear();
  if (checkpoint) {
    Checkpoint(moving.size() == 1 ? "Move Unit"
                                  : ("Move " + std::to_string(moving.size()) + " Units").c_str());
  }
  // A twin that cannot follow stays where it is; the selection still moves.
  std::vector<std::pair<int, std::pair<int, int>>> twin_moves;
  for (const auto& t : twins) {
    pf_unit u{};
    if (pf_map_unit(map_, t.first, &u) != PF_OK) continue;
    const SymMatrix m = SymOpMatrix(t.second);
    const int tx = u.x + m.a * dx + m.b * dy, ty = u.y + m.c * dx + m.d * dy;
    if (PlacementRefusal(tx, ty, u.type, ignore).empty()) {
      twin_moves.push_back({t.first, {tx, ty}});
    }
  }
  for (int i : moving) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) == PF_OK) {
      pf_map_move_unit(map_, i, u.x + dx, u.y + dy);
    }
  }
  for (const auto& t : twin_moves) {
    pf_map_move_unit(map_, t.first, t.second.first, t.second.second);
  }
  Bump();
  return true;
}

bool Editor::DeleteSelected() {
  if (!map_ || selected_.empty()) return false;
  Checkpoint(selected_.size() == 1 ? "Delete Unit" : "Delete Units");
  std::set<int> doomed = selected_;
  for (const auto& t : SymmetryTwins({selected_.begin(), selected_.end()})) {
    doomed.insert(t.first);
  }
  // Removing a unit renumbers everything after it, so delete from the back.
  int removed = 0;
  for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
    if (pf_map_remove_unit(map_, *it) == PF_OK) removed++;
  }
  selected_.clear();
  if (removed) Bump();
  return removed > 0;
}

bool Editor::EraseAt(int x, int y) {
  const int index = map_ ? pf_map_unit_at(map_, x, y) : -1;
  if (index < 0) return false;
  Checkpoint("Erase Unit");
  std::set<int> doomed{index};
  for (const auto& t : SymmetryTwins({index})) doomed.insert(t.first);
  bool gone = false;
  for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
    if (pf_map_remove_unit(map_, *it) == PF_OK) gone = true;
  }
  if (!gone) return false;
  // Indices after a removed unit have moved, so a held selection would point
  // at other units.
  if (doomed.size() > 1) selected_.clear();
  else selected_.erase(index);
  Bump();
  return true;
}

int Editor::MisplacementChecks() const {
  int checks = PF_MISPLACED_OFF_MAP;
  if (!allow_illegal_placement_) checks |= PF_MISPLACED_TERRAIN;
  if (!allow_stacked_units_) checks |= PF_MISPLACED_OVERLAP;
  return checks;
}

int Editor::MisplacedUnitCount() const {
  if (!map_) return 0;
  return pf_map_misplaced_units(map_, MisplacementChecks(), nullptr, 0);
}

int Editor::RemoveMisplacedUnits(int checks) {
  if (!map_) return 0;
  // Counted before the checkpoint rather than undone after an empty removal:
  // inside a group Checkpoint is a no-op, and the undo would then pop a step
  // belonging to whatever the group is doing.
  if (pf_map_misplaced_units(map_, checks, nullptr, 0) <= 0) return 0;
  Checkpoint("Remove Misplaced Units");
  const int removed = pf_map_remove_misplaced_units(map_, checks);
  // Every index after a removed unit has moved, so no held selection survives.
  ClearSelection();
  Bump();
  return removed;
}

bool Editor::ListsUnit(int type, bool with_unused) {
  // Never, whatever the option says: walls are terrain here, and the core
  // marks the two wall-as-unit ids as ones no editor should offer.
  if (pf_unit_never_offered(type)) return false;
  if (with_unused) return true;
  // `pf_unit_is_unused` is a subset of the opt-in set — the corpus test asserts
  // it — but both are asked so a future unused id that nobody remembered to add
  // to the opt-in table is still kept out of the palette.
  return !pf_unit_is_unused(type) && !pf_unit_needs_opt_in(type);
}

bool Editor::OffersUnit(int type) const {
  if (show_all_races) return true;
  const char race = pf_unit_race(type);
  // Neutral belongs to nobody, and a hero belongs to whoever the story says.
  if (race != 'h' && race != 'o') return true;
  if (pf_unit_category(type) == PF_CATEGORY_HERO) return true;
  if (!map_) return true;
  const int want = pf_map_race(map_, placing_owner);
  if (want != PF_RACE_HUMAN && want != PF_RACE_ORC) return true;
  return race == (want == PF_RACE_HUMAN ? 'h' : 'o');
}

int Editor::CounterpartFor(int type, int owner) const {
  if (show_all_races || !map_) return type;
  const char race = pf_unit_race(type);
  if (race != 'h' && race != 'o') return type;
  const int want = pf_map_race(map_, owner);
  if (want != PF_RACE_HUMAN && want != PF_RACE_ORC) return type;
  if (race == (want == PF_RACE_HUMAN ? 'h' : 'o')) return type;
  const int other = pf_unit_counterpart(type);
  return other < 0 ? type : other;   // a hero, or something unpaired
}

int Editor::TypeForOwner(int type, int owner, int x, int y) const {
  const int other = CounterpartFor(type, owner);
  if (other == type) return type;
  // The terrain-only check, the same one SwitchPlayerRace uses: the unit being
  // replaced is still standing here, so the whole question would answer
  // "occupied" about the thing we are about to remove.
  if (!allow_illegal_placement_ &&
      pf_map_placement_check(map_, x, y, other) != PF_PLACE_OK) {
    return type;
  }
  return other;
}

bool Editor::RetargetPlacingType() {
  const int becomes = CounterpartFor(placing_type, placing_owner);
  if (becomes == placing_type) return false;
  placing_type = becomes;
  return true;
}

int Editor::SetUnitOwnerAndValue(int index, int owner, int value) {
  if (!map_ || index < 0) return -1;
  pf_unit unit{};
  if (pf_map_unit(map_, index, &unit) != PF_OK) return -1;
  if (unit.owner == owner && unit.value == value) return index;
  Checkpoint("Change Unit");
  const int becomes = TypeForOwner(unit.type, owner, unit.x, unit.y);
  if (becomes == unit.type) {
    if (unit.owner != owner) pf_map_set_unit_owner(map_, index, owner);
    if (unit.value != value) pf_map_set_unit_value(map_, index, value);
    MarkMapChanged();
    return index;
  }
  pf_map_remove_unit(map_, index);
  const int added = pf_map_add_unit(map_, unit.x, unit.y, becomes, owner, value);
  // The selection is by index and the indices have all moved, so it is found
  // again by the one thing that did not: where the unit stands.
  ClearSelection();
  if (added >= 0) SelectAt(unit.x, unit.y, false);
  MarkMapChanged();
  return added;
}

bool Editor::SetSelectedOwner(int owner) {
  if (!map_ || selected_.empty()) return false;
  Checkpoint("Change Owner");
  bool changed = false;
  bool converted = false;
  // Where each selected unit stands, read as it is visited and before it is
  // touched. A conversion is a remove and an add, so the selection cannot be
  // kept by index — but a unit's tile does not move.
  std::vector<std::pair<int, int>> tiles;
  tiles.reserve(selected_.size());
  // Descending, so the indices still to be visited are the ones a removal below
  // them cannot have shifted. Adding appends, which disturbs neither.
  for (auto it = selected_.rbegin(); it != selected_.rend(); ++it) {
    const int index = *it;
    pf_unit unit{};
    if (pf_map_unit(map_, index, &unit) != PF_OK) continue;
    tiles.push_back({unit.x, unit.y});
    const int becomes = TypeForOwner(unit.type, owner, unit.x, unit.y);
    if (becomes == unit.type) {
      if (pf_map_set_unit_owner(map_, index, owner) == PF_OK) changed = true;
      continue;
    }
    pf_map_remove_unit(map_, index);
    if (pf_map_add_unit(map_, unit.x, unit.y, becomes, owner, unit.value) >= 0) {
      changed = converted = true;
    }
  }
  if (converted) {
    std::set<int> found;
    for (const auto& [x, y] : tiles) {
      const int index = pf_map_unit_at(map_, x, y);
      if (index >= 0) found.insert(index);
    }
    selected_.swap(found);
  }
  if (changed) Bump();
  return changed;
}

bool Editor::SetSelectedActivity(int active) {
  if (!map_ || selected_.empty()) return false;
  Checkpoint(active ? "Set Active" : "Set Passive");
  const uint16_t want = uint16_t(active ? 1 : 0);
  bool changed = false;
  for (int index : selected_) {
    pf_unit unit{};
    if (pf_map_unit(map_, index, &unit) != PF_OK) continue;
    // A gold mine or an oil patch keeps an amount in this field rather than a
    // flag, so the same write that turns a footman passive would empty a mine.
    if (pf_unit_resource(unit.type) != 0) continue;
    if (unit.value == want) continue;
    if (pf_map_set_unit_value(map_, index, want) == PF_OK) changed = true;
  }
  if (changed) Bump();
  return changed;
}

int Editor::SelectedActivity() const {
  if (!map_) return -1;
  int seen = -1;
  for (int index : selected_) {
    pf_unit unit{};
    if (pf_map_unit(map_, index, &unit) != PF_OK) continue;
    if (pf_unit_resource(unit.type) != 0) continue;
    const int state = unit.value ? 1 : 0;
    if (seen < 0) seen = state;
    else if (seen != state) return -1;      // a mixed selection ticks neither
  }
  return seen;
}

// ------------------------------------------------------- terrain selection

void Editor::ClearTerrainSelection() {
  terrain_selection_ = {};
  terrain_mask_.clear();
  terrain_selected_count_ = 0;
}

bool Editor::TerrainSelected(int x, int y) const {
  if (terrain_mask_.empty() || !map_) return false;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (x < 0 || y < 0 || x >= w || y >= h) return false;
  return terrain_mask_[size_t(y) * size_t(w) + size_t(x)] != 0;
}

void Editor::RebuildTerrainBounds() {
  terrain_selection_ = {};
  terrain_selected_count_ = 0;
  if (!map_ || terrain_mask_.empty()) return;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      if (!terrain_mask_[size_t(y) * size_t(w) + size_t(x)]) continue;
      terrain_selected_count_++;
      x0 = std::min(x0, x); y0 = std::min(y0, y);
      x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
  }
  // Nothing left in it: drop the mask too, so "is anything selected" stays one
  // cheap test and a subtracted-away selection really is gone.
  if (x1 < x0) { terrain_mask_.clear(); return; }
  terrain_selection_ = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

void Editor::SelectTerrain(int x, int y, int w, int h, Pick how) {
  if (!map_) { ClearTerrainSelection(); return; }
  if (w <= 0 || h <= 0) {
    // A degenerate drag replaces with nothing and adds nothing; subtracting
    // nothing leaves what was there.
    if (how == Pick::kReplace) ClearTerrainSelection();
    return;
  }
  const int mw = pf_map_width(map_), mh = pf_map_height(map_);
  const int x0 = std::max(0, std::min(x, mw - 1));
  const int y0 = std::max(0, std::min(y, mh - 1));
  const int x1 = std::min(mw, x0 + w), y1 = std::min(mh, y0 + h);

  if (how == Pick::kReplace) terrain_mask_.clear();
  // Subtracting from nothing has nothing to take away, and must not conjure a
  // full mask to take it out of.
  if (terrain_mask_.empty() && how == Pick::kSubtract) return;
  if (terrain_mask_.size() != size_t(mw) * size_t(mh)) {
    terrain_mask_.assign(size_t(mw) * size_t(mh), 0);
  }
  const uint8_t value = how == Pick::kSubtract ? 0 : 1;
  for (int ty = y0; ty < y1; ty++) {
    for (int tx = x0; tx < x1; tx++) {
      terrain_mask_[size_t(ty) * size_t(mw) + size_t(tx)] = value;
    }
  }
  RebuildTerrainBounds();
}

void Editor::SelectAllTerrain() {
  if (map_) SelectTerrain(0, 0, pf_map_width(map_), pf_map_height(map_));
}

int Editor::FillTerrainSelection() {
  const TileRect rect = terrain_selection_;
  if (!map_ || rect.empty()) return 0;
  Checkpoint("Fill");
  const Guard guard = TakeGuard(true);
  grouping_ = true;
  painted_ = {};
  int painted = 0;
  // Painting tile by tile lets the corner model fit the edges, which is what
  // makes a filled region blend with what surrounds it. The box is only where to
  // look; the mask says which of those tiles were asked for.
  for (int y = rect.y; y < rect.y + rect.h; y++) {
    for (int x = rect.x; x < rect.x + rect.w; x++) {
      if (!TerrainSelected(x, y)) continue;
      if (PaintOne(x, y, 1)) painted++;
    }
  }
  KeepGuarded(guard);
  grouping_ = false;
  painted_ = {};
  painted_mask_.clear();
  pf_map_rebuild_regions(map_);
  if (painted) Bump();
  return painted;
}

namespace {

/// Put `add` into `mask` the way a pick says. Both are map-sized, or `mask`
/// is empty for nothing selected.
void CombineMask(std::vector<uint8_t>& mask, const std::vector<uint8_t>& add, Editor::Pick how) {
  if (how == Editor::Pick::kReplace) {
    mask = add;
    return;
  }
  if (mask.empty()) {
    // Subtracting from nothing leaves nothing.
    if (how == Editor::Pick::kAdd) mask = add;
    return;
  }
  for (size_t i = 0; i < mask.size() && i < add.size(); i++) {
    if (add[i]) mask[i] = how == Editor::Pick::kAdd ? 1 : 0;
  }
}

}  // namespace

int Editor::SelectPolygon(const std::vector<double>& xy, Pick how) {
  if (!map_) return 0;
  // The tiles whose middle is inside, by the even-odd rule (StarDraft's
  // lasso): a line that crosses itself leaves the crossed part out.
  const std::vector<uint8_t> in = PolygonMask(xy);
  const int count = int(std::count(in.begin(), in.end(), uint8_t(1)));
  if (count == 0) {
    if (how == Pick::kReplace) ClearTerrainSelection();
    return 0;
  }
  CombineMask(terrain_mask_, in, how);
  RebuildTerrainBounds();
  return count;
}

std::vector<uint8_t> Editor::ConnectedTiles(int x, int y, WandMatch match) const {
  std::vector<uint8_t> out;
  if (!map_ || !InBounds(x, y)) return out;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  out.assign(size_t(w) * size_t(h), 0);
  // The terrain: what the tile mostly is, so a lake takes its shore tiles that
  // are mostly water. The tile: the same terrain in each of its four quarters,
  // StarDraft's "same tile or same solid terrain" — not the tile's value,
  // because the inside of a wood is solid forest tiles and edge tiles with
  // forest in all four quarters, mixed (17 of 25 edge tiles on a painted 5 x 5).
  auto key = [&](int tx, int ty) {
    const uint16_t t = uint16_t(pf_map_tile_at(map_, tx, ty));
    if (match == WandMatch::kTerrain) return pf_tile_dominant_terrain(t);
    uint8_t q[4] = {};
    pf_tile_quadrants(t, q);
    return int(q[0]) | int(q[1]) << 8 | int(q[2]) << 16 | int(q[3]) << 24;
  };
  const int want = key(x, y);
  std::vector<std::pair<int, int>> todo{{x, y}};
  out[size_t(y) * size_t(w) + size_t(x)] = 1;
  while (!todo.empty()) {
    const auto [cx, cy] = todo.back();
    todo.pop_back();
    const int nx[4] = {cx - 1, cx + 1, cx, cx}, ny[4] = {cy, cy, cy - 1, cy + 1};
    for (int k = 0; k < 4; k++) {
      if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h) continue;
      uint8_t& seen = out[size_t(ny[k]) * size_t(w) + size_t(nx[k])];
      if (seen || key(nx[k], ny[k]) != want) continue;
      seen = 1;
      todo.push_back({nx[k], ny[k]});
    }
  }
  return out;
}

int Editor::SelectConnected(int x, int y, WandMatch match, Pick how) {
  const std::vector<uint8_t> reached = ConnectedTiles(x, y, match);
  if (reached.empty()) return 0;
  CombineMask(terrain_mask_, reached, how);
  RebuildTerrainBounds();
  return int(std::count(reached.begin(), reached.end(), uint8_t(1)));
}

void Editor::InvertTerrainSelection() {
  if (!map_) return;
  const size_t n = size_t(pf_map_width(map_)) * size_t(pf_map_height(map_));
  if (terrain_mask_.size() != n) {
    terrain_mask_.assign(n, 1);
  } else {
    for (uint8_t& v : terrain_mask_) v = v ? 0 : 1;
  }
  RebuildTerrainBounds();
}

bool Editor::GrowTerrainSelection(int by) {
  if (!map_ || terrain_mask_.empty() || by == 0) return false;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  const std::vector<uint8_t> before = terrain_mask_;
  const bool grow = by > 0;
  for (int step = 0; step < std::abs(by); step++) {
    std::vector<uint8_t> next(terrain_mask_.size(), 0);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        // Grow: any of the nine is selected. Shrink: all nine are, with the
        // map's outside counted as selected.
        bool any = false, all = true;
        for (int dy = -1; dy <= 1; dy++) {
          for (int dx = -1; dx <= 1; dx++) {
            const int nx = x + dx, ny = y + dy;
            const bool on = nx < 0 || ny < 0 || nx >= w || ny >= h
                                ? !grow
                                : terrain_mask_[size_t(ny) * size_t(w) + size_t(nx)] != 0;
            any = any || on;
            all = all && on;
          }
        }
        next[size_t(y) * size_t(w) + size_t(x)] = grow ? any : all;
      }
    }
    terrain_mask_ = std::move(next);
  }
  RebuildTerrainBounds();
  return terrain_mask_ != before;
}

// ---------------------------------------------------------- acting in bulk

namespace {

/// A small xorshift, so a scatter does not depend on the host's rand().
struct Xorshift {
  uint32_t state;
  explicit Xorshift(uint32_t seed) : state(seed ? seed : 1u) {}
  double next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return double(state) / 4294967296.0;
  }
};

}  // namespace

TileRect Editor::BulkScope() const {
  if (!terrain_selection_.empty()) return terrain_selection_;
  if (!map_) return {};
  return {0, 0, pf_map_width(map_), pf_map_height(map_)};
}

bool Editor::InBulkScope(int x, int y) const {
  // No selection means the scope is the map, and every tile is in it.
  if (terrain_selection_.empty()) return true;
  return TerrainSelected(x, y);
}

int Editor::CountTerrain(int terrain) const {
  const TileRect box = BulkScope();
  if (!map_ || box.empty()) return 0;
  int n = 0;
  for (int y = box.y; y < box.y + box.h; y++) {
    for (int x = box.x; x < box.x + box.w; x++) {
      if (!InBulkScope(x, y)) continue;
      const int tile = pf_map_tile_at(map_, x, y);
      if (tile >= 0 && pf_tile_dominant_terrain(uint16_t(tile)) == terrain) n++;
    }
  }
  return n;
}

int Editor::ReplaceTerrain(int from, int to) {
  const TileRect box = BulkScope();
  if (!map_ || box.empty() || from == to) return 0;

  // Collect first: painting changes tiles underneath the scan, and a scan that
  // walks into its own results would chase the replacement across the map.
  // Protected tiles and those the mask leaves out are no targets.
  const Guard guard = TakeGuard(true);
  std::vector<uint8_t> guarded(size_t(pf_map_width(map_)) * size_t(pf_map_height(map_)), 0);
  for (int i : guard.at) guarded[size_t(i)] = 1;
  std::vector<std::pair<int, int>> targets;
  for (int y = box.y; y < box.y + box.h; y++) {
    for (int x = box.x; x < box.x + box.w; x++) {
      if (!InBulkScope(x, y) || guarded[size_t(y) * size_t(pf_map_width(map_)) + size_t(x)]) continue;
      const int tile = pf_map_tile_at(map_, x, y);
      if (tile >= 0 && pf_tile_dominant_terrain(uint16_t(tile)) == from) {
        targets.emplace_back(x, y);
      }
    }
  }
  if (targets.empty()) return 0;

  Checkpoint("Replace Terrain");
  grouping_ = true;
  painted_ = {};
  // Several passes: painting one tile refits its neighbours, which can put a
  // tile painted a moment ago back the way it was. It settles within a few, and
  // the cap stops a pair of terrains that cannot coexist from spinning.
  constexpr int kMaxPasses = 8;
  for (int pass = 0; pass < kMaxPasses; pass++) {
    int remaining = 0;
    for (const auto& at : targets) {
      // The shade this tile will end up, so the settled test is against what
      // will really be there. Comparing against `to` alone would never settle
      // for a tile the mixture sends to the other drawing.
      const int want = ShadedTerrain(to, at.first, at.second);
      const int tile = pf_map_tile_at(map_, at.first, at.second);
      if (tile >= 0 && pf_tile_dominant_terrain(uint16_t(tile)) != want) {
        MarkPainted(at.first, at.second, 1);
        pf_map_paint_terrain(map_, at.first, at.second, want, 1);
        remaining++;
      }
    }
    if (!remaining) break;
  }
  KeepGuarded(guard);
  grouping_ = false;
  painted_ = {};
  painted_mask_.clear();
  pf_map_rebuild_regions(map_);
  Bump();
  return int(targets.size());
}

Editor::BulkResult Editor::DecorateTerrain(int terrain, double density,
                                           uint32_t seed) {
  BulkResult result;
  const TileRect box = BulkScope();
  if (!map_ || box.empty()) return result;
  const double clamped = density < 0.0 ? 0.0 : (density > 1.0 ? 1.0 : density);
  if (clamped == 0.0) return result;

  Xorshift rng(seed);
  const Guard guard = TakeGuard(true);
  std::vector<uint8_t> guarded(size_t(pf_map_width(map_)) * size_t(pf_map_height(map_)), 0);
  for (int i : guard.at) guarded[size_t(i)] = 1;
  std::vector<std::pair<int, int>> targets;
  for (int y = box.y; y < box.y + box.h; y++) {
    for (int x = box.x; x < box.x + box.w; x++) {
      // The die is rolled for every tile of the box, in scope or not, so that
      // one seed describes one scatter however the selection is shaped.
      const bool hit = rng.next() < clamped;
      if (hit && InBulkScope(x, y) && !guarded[size_t(y) * size_t(pf_map_width(map_)) + size_t(x)]) targets.emplace_back(x, y);
    }
  }
  if (targets.empty()) return result;

  Checkpoint("Decorate Terrain");
  grouping_ = true;
  painted_ = {};
  // What the map already could not stand is grandfathered, exactly as a brush
  // stroke grandfathers it: real maps carry units our placement rule would
  // refuse, and a scatter in one corner must not take a base out of another.
  // Snapshot regardless of the option, so toggling it cannot widen the sweep.
  pre_stranded_ = StrandedNow();
  for (const auto& at : targets) {
    MarkPainted(at.first, at.second, 1);
    const int want = ShadedTerrain(terrain, at.first, at.second);
    if (pf_map_paint_terrain(map_, at.first, at.second, want, 1) == PF_OK) {
      result.changed++;
    }
  }
  KeepGuarded(guard);
  grouping_ = false;
  painted_ = {};
  painted_mask_.clear();
  // After the whole scatter rather than per tile: legalisation reaches past the
  // tile painted, so a unit beside a seeded tree can be stranded by a tile that
  // is not the one under it, and a unit is only really stranded once the
  // terrain has stopped moving.
  result.removed = RemoveStrandedUnits();
  pf_map_rebuild_regions(map_);
  if (result.changed) Bump();
  return result;
}

int Editor::CountUnitsOfType(int type, bool selected_only) const {
  if (!map_) return 0;
  int n = 0;
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    if (selected_only && !selected_.count(i)) continue;
    pf_unit unit{};
    if (pf_map_unit(map_, i, &unit) == PF_OK && unit.type == type) n++;
  }
  return n;
}

Editor::BulkResult Editor::ReplaceUnitType(int from, int to, bool selected_only) {
  BulkResult result;
  if (!map_ || from == to) return result;

  // Decide before editing, so a replace that converts nothing costs no undo
  // step: pressing it on the wrong type should not eat the step the user was
  // about to undo back to.
  struct Target { int index; pf_unit unit; };
  std::vector<Target> legal;
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    if (selected_only && !selected_.count(i)) continue;
    pf_unit unit{};
    if (pf_map_unit(map_, i, &unit) != PF_OK || unit.type != from) continue;
    if (allow_illegal_placement_ ||
        pf_map_placement_check(map_, unit.x, unit.y, to) == 0) {
      legal.push_back({i, unit});
    } else {
      result.skipped++;
    }
  }
  if (legal.empty()) return result;

  Checkpoint("Replace Units");
  // Back to front: removing a unit renumbers the ones after it.
  for (auto it = legal.rbegin(); it != legal.rend(); ++it) {
    pf_map_remove_unit(map_, it->index);
    if (pf_map_add_unit(map_, it->unit.x, it->unit.y, to, it->unit.owner,
                        it->unit.value) >= 0) {
      result.changed++;
    } else {
      result.skipped++;
    }
  }
  ClearSelection();
  if (result.changed) Bump();
  return result;
}

Editor::BulkResult Editor::SwitchPlayerRace(int owner, int race) {
  BulkResult result;
  if (!map_ || owner < 0 || owner >= PF_PLAYER_COUNT) return result;
  const char want = race == 0 ? 'h' : 'o';

  struct Target { int index; pf_unit unit; int other; };
  std::vector<Target> legal;
  const int count = pf_map_unit_count(map_);
  for (int i = 0; i < count; i++) {
    pf_unit unit{};
    if (pf_map_unit(map_, i, &unit) != PF_OK || unit.owner != owner) continue;
    const char unit_race = pf_unit_race(unit.type);
    if (unit_race == 'n' || unit_race == want) continue;
    const int other = pf_unit_counterpart(unit.type);
    if (other < 0) { result.kept++; continue; }   // a hero, or something unpaired
    if (allow_illegal_placement_ ||
        pf_map_placement_check(map_, unit.x, unit.y, other) == 0) {
      legal.push_back({i, unit, other});
    } else {
      result.skipped++;
    }
  }

  const bool side_already = pf_map_race(map_, owner) == race;
  if (legal.empty() && side_already) return result;

  Checkpoint("Switch Race");
  for (auto it = legal.rbegin(); it != legal.rend(); ++it) {
    pf_map_remove_unit(map_, it->index);
    if (pf_map_add_unit(map_, it->unit.x, it->unit.y, it->other, it->unit.owner,
                        it->unit.value) >= 0) {
      result.changed++;
    } else {
      result.skipped++;
    }
  }
  // SIDE follows the units. The two disagreeing is what makes a swapped base
  // unbuildable rather than merely odd.
  pf_map_set_race(map_, owner, race);
  ClearSelection();
  Bump();
  return result;
}

int Editor::PickUnitType(int x, int y) {
  return map_ ? PickUnitTypeOf(pf_map_unit_at(map_, x, y)) : -1;
}

int Editor::PickUnitTypeOf(int index) {
  if (!map_ || index < 0) return -1;
  pf_unit unit{};
  if (pf_map_unit(map_, index, &unit) != PF_OK) return -1;
  placing_type = unit.type;
  // The owner too: picking a blue tower to lay more of almost never means laying
  // red ones. Scenery is the exception the core already enforces.
  //
  // Unless the map was hand-edited into one of the seven slots the game does not
  // support. Nothing offers those any more, so adopting one would arm an owner
  // the dropdown cannot show and no menu can get back to.
  if (pf_player_is_supported(unit.owner)) placing_owner = unit.owner;
  SetTool(Tool::kPlace);
  return index;
}

// ------------------------------------------------------------- movement

int Editor::MovementOverrides() const {
  const TileRect box = BulkScope();
  if (!map_ || box.empty()) return 0;
  int n = 0;
  for (int y = box.y; y < box.y + box.h; y++) {
    for (int x = box.x; x < box.x + box.w; x++) {
      if (!InBulkScope(x, y)) continue;
      const int tile = pf_map_tile_at(map_, x, y);
      if (tile < 0) continue;
      if (pf_map_movement_at(map_, x, y) != pf_tile_movement(tile)) n++;
    }
  }
  return n;
}

int Editor::ResetMovement() {
  const TileRect box = BulkScope();
  if (!map_ || box.empty()) return 0;
  // Decide first: a reset that changes nothing must not cost an undo step.
  if (MovementOverrides() == 0) return 0;
  Checkpoint("Reset Movement");
  // The core takes a rectangle, and the selection may not be one. A row at a
  // time, one call per unbroken run of selected tiles: the runs are exactly the
  // rectangles the selection is made of, so nothing outside it is touched and
  // the whole thing is still one undo step.
  int changed = 0;
  for (int y = box.y; y < box.y + box.h; y++) {
    int run = -1;
    for (int x = box.x; x <= box.x + box.w; x++) {
      const bool inside = x < box.x + box.w && InBulkScope(x, y);
      if (inside && run < 0) run = x;
      if (inside || run < 0) continue;
      changed += pf_map_reset_movement(map_, run, y, x - run, 1);
      run = -1;
    }
  }
  if (changed) Bump();
  return changed;
}

// ------------------------------------------------------------------ stamps

bool Editor::CaptureTerrainSelection(StampBrush& out) const {
  const TileRect box = terrain_selection_;
  if (!map_ || box.empty()) return false;
  out = {};
  out.w = box.w;
  out.h = box.h;
  out.tiles.assign(size_t(box.w) * size_t(box.h), 0);
  out.mask.assign(size_t(box.w) * size_t(box.h), 0);
  for (int y = 0; y < box.h; y++) {
    for (int x = 0; x < box.w; x++) {
      const size_t i = size_t(y) * size_t(box.w) + size_t(x);
      if (!TerrainSelected(box.x + x, box.y + y)) continue;
      out.tiles[i] = uint16_t(pf_map_tile_at(map_, box.x + x, box.y + y));
      out.mask[i] = 1;
    }
  }
  return true;
}

void Editor::ArmStamp(StampBrush stamp) {
  if (stamp.w <= 0 || stamp.h <= 0 ||
      stamp.tiles.size() != size_t(stamp.w) * size_t(stamp.h) ||
      stamp.mask.size() != stamp.tiles.size()) {
    return;
  }
  SetTool(Tool::kPaint);
  pasting_ = false;
  stamp_ = std::move(stamp);
  stamping_ = true;
}

void Editor::DisarmStamp() {
  if (stamp_run_) EndStampRun();
  stamping_ = false;
}

void Editor::StampOrigin(int x, int y, int& ox, int& oy) const {
  ox = x - stamp_.w / 2;
  oy = y - stamp_.h / 2;
}

void Editor::BeginStampRun() {
  if (stamp_run_ || !map_) return;
  stamp_run_ = true;
  stamp_run_checkpointed_ = false;
  stamp_run_placed_ = 0;
  pre_stranded_ = StrandedNow();
}

bool Editor::PlaceStampAt(int ox, int oy) {
  if (!map_ || !stamping_ || stamp_.w <= 0) return false;
  if (stamp_run_ && stamp_run_placed_ > 0 &&
      std::abs(ox - stamp_last_x_) < stamp_.w &&
      std::abs(oy - stamp_last_y_) < stamp_.h) {
    return false;
  }
  const int mw = pf_map_width(map_), mh = pf_map_height(map_);
  const int x0 = std::max(0, ox), y0 = std::max(0, oy);
  const int x1 = std::min(mw, ox + stamp_.w), y1 = std::min(mh, oy + stamp_.h);
  int inside = 0;
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) inside += stamp_.has(x - ox, y - oy) ? 1 : 0;
  }
  if (inside == 0) {
    last_refusal = "the stamp is off the map there";
    return false;
  }
  // The checkpoint waits for the first stamp that lands, so a press off the
  // map costs no undo step.
  if (!stamp_run_checkpointed_) {
    if (!stamp_run_) pre_stranded_ = StrandedNow();
    Checkpoint("Place Custom Terrain");
    stamp_run_checkpointed_ = stamp_run_;
  }
  const int cw = x1 - x0, ch = y1 - y0;
  const Guard guard = TakeGuard(false);
  if (fit_pasted_edges) {
    // The seam is a paste's: the stamp's ground goes in as corner terrains,
    // which refits the tiles round it, and then its own tiles are laid as they
    // are. A scratch map turns the tiles into corners; where the mask has a hole
    // it holds the map's own tile, so the corners on that edge are the map's.
    pf_status st = PF_OK;
    if (pf_map* scratch = pf_map_create(cw, ch, pf_map_tileset(map_), &st)) {
      std::vector<uint8_t> holes(size_t(cw) * size_t(ch), 0);
      bool any_hole = false;
      for (int y = 0; y < ch; y++) {
        for (int x = 0; x < cw; x++) {
          const bool in = stamp_.has(x0 + x - ox, y0 + y - oy);
          const int tile = in ? stamp_.tiles[size_t(y0 + y - oy) * size_t(stamp_.w) + size_t(x0 + x - ox)]
                              : pf_map_tile_at(map_, x0 + x, y0 + y);
          pf_map_set_tile(scratch, x, y, tile);
          holes[size_t(y) * size_t(cw) + size_t(x)] = in ? 1 : 0;
          any_hole = any_hole || !in;
        }
      }
      if (pf_clipboard* clip = pf_clipboard_copy_masked(scratch, 0, 0, cw, ch, any_hole ? holes.data() : nullptr, 1, 0)) {
        pf_map_paste_ex(map_, clip, x0, y0, 1);
        pf_clipboard_free(clip);
      }
      pf_map_free(scratch);
    }
  }
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      if (!stamp_.has(x - ox, y - oy)) continue;
      const int tile = stamp_.tiles[size_t(y - oy) * size_t(stamp_.w) + size_t(x - ox)];
      pf_map_set_tile(map_, x, y, tile);
      // The movement layer follows the ground, as it does after a brush.
      pf_map_set_movement(map_, x, y, pf_tile_movement(tile));
    }
  }
  KeepGuarded(guard);
  stamp_last_x_ = ox;
  stamp_last_y_ = oy;
  stamp_run_placed_++;
  last_refusal.clear();
  if (!stamp_run_) {
    RemoveStrandedUnits();
    pf_map_rebuild_regions(map_);
  }
  Bump();
  return true;
}

int Editor::EndStampRun() {
  if (!stamp_run_) return 0;
  stamp_run_ = false;
  if (stamp_run_placed_ == 0) return 0;
  const int stranded = RemoveStrandedUnits();
  pf_map_rebuild_regions(map_);
  Bump();
  return stranded;
}

// ------------------------------------------------------------------ resize

const std::vector<int>& Editor::MapSizes() {
  static const std::vector<int> kSizes = {32, 64, 96, 128};
  return kSizes;
}

int Editor::SnapMapSize(int side) {
  int best = MapSizes().front();
  for (int s : MapSizes()) {
    if (std::abs(s - side) < std::abs(best - side)) best = s;
  }
  return best;
}

Editor::ResizeFrame Editor::CurrentResizeFrame() const {
  if (!map_) return {};
  return {0, 0, SnapMapSize(std::max(pf_map_width(map_), pf_map_height(map_)))};
}

Editor::ResizeFrame Editor::ClampResizeFrame(ResizeFrame f, int map_w, int map_h) {
  f.size = SnapMapSize(f.size);
  f.x = std::max(1 - f.size, std::min(f.x, map_w - 1));
  f.y = std::max(1 - f.size, std::min(f.y, map_h - 1));
  return f;
}

Editor::ResizeFrame Editor::DragResizeFrame(const ResizeFrame& from, ResizeHandle handle, int dx, int dy, int map_w, int map_h) {
  ResizeFrame f = from;
  const int right = from.x + from.size, bottom = from.y + from.size;
  // A corner takes whichever way the pointer went further: the frame is
  // square, so one number decides it.
  auto pick = [](int a, int b) { return std::abs(a) >= std::abs(b) ? a : b; };
  switch (handle) {
    case ResizeHandle::kNone: return from;
    case ResizeHandle::kMove: f.x += dx; f.y += dy; break;
    case ResizeHandle::kRight: f.size = SnapMapSize(from.size + dx); break;
    case ResizeHandle::kBottom: f.size = SnapMapSize(from.size + dy); break;
    case ResizeHandle::kLeft: f.size = SnapMapSize(from.size - dx); f.x = right - f.size; break;
    case ResizeHandle::kTop: f.size = SnapMapSize(from.size - dy); f.y = bottom - f.size; break;
    case ResizeHandle::kBottomRight: f.size = SnapMapSize(from.size + pick(dx, dy)); break;
    case ResizeHandle::kTopLeft:
      f.size = SnapMapSize(from.size - pick(dx, dy));
      f.x = right - f.size;
      f.y = bottom - f.size;
      break;
    case ResizeHandle::kTopRight:
      f.size = SnapMapSize(from.size + pick(dx, -dy));
      f.y = bottom - f.size;
      break;
    case ResizeHandle::kBottomLeft:
      f.size = SnapMapSize(from.size + pick(-dx, dy));
      f.x = right - f.size;
      break;
  }
  return ClampResizeFrame(f, map_w, map_h);
}

int Editor::UnitsLostByResize(const ResizeFrame& f) const {
  if (!map_) return 0;
  int lost = 0;
  for (int i = 0, n = pf_map_unit_count(map_); i < n; i++) {
    pf_unit u{};
    if (pf_map_unit(map_, i, &u) != PF_OK) continue;
    int fw = 1, fh = 1;
    pf_map_unit_footprint(map_, u.type, &fw, &fh);
    const int x = int(u.x) - f.x, y = int(u.y) - f.y;
    if (x < 0 || y < 0 || x + fw > f.size || y + fh > f.size) lost++;
  }
  return lost;
}

std::string Editor::ResizeReadout(const ResizeFrame& f, int map_w, int map_h) {
  std::string out = std::to_string(f.size) + " x " + std::to_string(f.size);
  const struct { int delta; const char* side; } sides[] = {
      {-f.x, "left"}, {-f.y, "top"}, {f.x + f.size - map_w, "right"}, {f.y + f.size - map_h, "bottom"}};
  for (const auto& s : sides) {
    if (s.delta == 0) continue;
    out += std::string(", ") + (s.delta > 0 ? "+" : "") + std::to_string(s.delta) + " " + s.side;
  }
  return out;
}

int Editor::ResizeMap(const ResizeFrame& f) {
  if (!map_) return -1;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (f.x == 0 && f.y == 0 && f.size == w && f.size == h) {
    last_refusal = "the map is already that size";
    return -1;
  }
  Checkpoint("Resize Map");
  pf_status st = PF_OK;
  const int dropped = pf_map_resize(map_, f.size, f.size, -f.x, -f.y, &st);
  if (dropped < 0) {
    // A resize the core refused changed nothing and must not leave an undo step.
    pf_map_undo(map_);
    last_refusal = "the map could not be resized";
    return -1;
  }
  ClearSelection();
  ClearTerrainSelection();
  // The protection moves with the ground it was on (TER-43).
  if (!protected_.empty() && protected_.size() == size_t(w) * size_t(h)) {
    std::vector<uint8_t> moved(size_t(f.size) * size_t(f.size), 0);
    protected_count_ = 0;
    for (int y = 0; y < f.size; y++) {
      for (int x = 0; x < f.size; x++) {
        const int ox = x + f.x, oy = y + f.y;
        if (ox < 0 || oy < 0 || ox >= w || oy >= h || !protected_[size_t(oy) * size_t(w) + size_t(ox)]) continue;
        moved[size_t(y) * size_t(f.size) + size_t(x)] = 1;
        protected_count_++;
      }
    }
    protected_ = std::move(moved);
  }
  pasting_ = false;
  last_refusal.clear();
  Bump();
  return dropped;
}

// ------------------------------------------------------ brush footprint

std::vector<std::pair<int, int>> Editor::BrushOffsets(int shape) const {
  std::vector<std::pair<int, int>> out;
  const int w = BrushWidth(), h = BrushHeight();
  const bool round = shape == PF_BRUSH_CIRCLE || shape == PF_BRUSH_SCATTER;
  if (BrushLinked() && round && w > 1) {
    // The core's disc, so a linked round brush is the shape it always was.
    std::vector<int> pts(size_t(w) * size_t(w) * 2);
    const int n = pf_brush_points(0, 0, w, PF_BRUSH_CIRCLE, 1.0f, nullptr, pts.data(), int(pts.size()));
    for (int i = 0; i < n && size_t(i) * 2 + 1 < pts.size(); i++) out.push_back({pts[size_t(i) * 2], pts[size_t(i) * 2 + 1]});
    return out;
  }
  // Odd sizes are centred on the tile, as the core's square is; an even one
  // reaches a tile further right and down.
  const int x0 = -(w - 1) / 2, y0 = -(h - 1) / 2;
  for (int dy = 0; dy < h; dy++) {
    for (int dx = 0; dx < w; dx++) {
      if (round) {
        // The tiles whose middle is inside the ellipse the box holds.
        const double nx = (dx + 0.5 - w / 2.0) / (w / 2.0), ny = (dy + 0.5 - h / 2.0) / (h / 2.0);
        if (nx * nx + ny * ny > 1.0 + 1e-9) continue;
      }
      out.push_back({x0 + dx, y0 + dy});
    }
  }
  return out;
}

std::vector<std::pair<int, int>> Editor::BrushFootprint(int x, int y) const {
  std::vector<std::pair<int, int>> out;
  if (brush_shape == kShapeFill) return {{x, y}};
  for (const auto& [dx, dy] : BrushOffsets(brush_shape >= kShapeFill ? PF_BRUSH_SQUARE : brush_shape)) out.push_back({x + dx, y + dy});
  return out;
}

// ---------------------------------------------------------------- jumble

namespace {
uint32_t Mix32(uint32_t a) {
  a ^= a >> 16;
  a *= 0x7feb352du;
  a ^= a >> 15;
  a *= 0x846ca68bu;
  a ^= a >> 16;
  return a;
}
uint32_t Hash3(uint32_t seed, int x, int y) {
  return Mix32(seed ^ Mix32(uint32_t(x) * 0x9e3779b1u ^ Mix32(uint32_t(y) + 0x632be5abu)));
}
bool IsGround(int terrain) { return terrain >= PF_TERRAIN_WATER_DARK && terrain <= PF_TERRAIN_MOUNTAIN; }
}  // namespace

bool Editor::JumbleAt(int x, int y) {
  if (!map_ || !InBounds(x, y)) return false;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  // The terrains already under the brush, and the corners of its tiles.
  std::set<int> found;
  std::set<std::pair<int, int>> corners;
  for (const auto& [tx, ty] : BrushFootprint(x, y)) {
    if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
    uint8_t q[4] = {};
    pf_tile_quadrants(uint16_t(pf_map_tile_at(map_, tx, ty)), q);
    for (uint8_t t : q)
      if (IsGround(t)) found.insert(t);
    for (int cy = ty; cy <= ty + 1; cy++)
      for (int cx = tx; cx <= tx + 1; cx++) corners.insert({cx, cy});
  }
  if (found.size() < 2) return false;
  const std::vector<int> terrains(found.begin(), found.end());
  // A new draw each dab: going over a place again jumbles it again.
  scatter_seed_ = scatter_seed_ * 1664525u + 1013904223u;
  bool ok = false;
  for (const auto& [cx, cy] : corners) {
    const int t = terrains[Hash3(scatter_seed_, cx, cy) % terrains.size()];
    ok = PaintCornerTerrain(cx, cy, t) || ok;
  }
  return ok;
}

// ------------------------------------------------------------- patches

bool Editor::TogglePatchTerrain(int terrain) {
  auto it = std::find(patch_terrains.begin(), patch_terrains.end(), terrain);
  if (it != patch_terrains.end()) {
    patch_terrains.erase(it);
    return false;
  }
  patch_terrains.push_back(terrain);
  return true;
}

int Editor::PatchTerrainAt(const std::vector<int>& terrains, int mix, int x, int y, uint32_t seed) {
  if (terrains.empty()) return -1;
  const int cell = 11 - std::max(1, std::min(10, mix));
  const int gx = x / cell, gy = y / cell;
  const double px = x + 0.5, py = y + 0.5;
  double best = 1e18;
  uint32_t pick = 0;
  // The nearest of the points of the nine cells round it: one point a cell,
  // somewhere in the cell, so patches are blobs and not squares.
  for (int cy = gy - 1; cy <= gy + 1; cy++) {
    for (int cx = gx - 1; cx <= gx + 1; cx++) {
      const uint32_t hsh = Hash3(seed, cx, cy);
      const double fx = (cx + (hsh & 0xffff) / 65536.0) * cell, fy = (cy + (hsh >> 16) / 65536.0) * cell;
      const double d = (fx - px) * (fx - px) + (fy - py) * (fy - py);
      if (d < best) best = d, pick = Mix32(hsh);
    }
  }
  return terrains[pick % terrains.size()];
}

int Editor::FillPatchesAt(int x, int y) {
  if (!map_ || !InBounds(x, y)) return 0;
  std::vector<int> terrains{TerrainOfBrush()};
  for (int t : patch_terrains)
    if (std::find(terrains.begin(), terrains.end(), t) == terrains.end()) terrains.push_back(t);
  const int w = pf_map_width(map_);
  // The region the bucket floods: the connected tiles of the clicked terrain,
  // held to the selection when there is one.
  std::vector<uint8_t> region = ConnectedTiles(x, y, WandMatch::kTerrain);
  if (region.empty()) return 0;
  std::vector<std::pair<int, int>> cells;
  for (size_t i = 0; i < region.size(); i++) {
    const int tx = int(i) % w, ty = int(i) / w;
    if (region[i] && InBulkScope(tx, ty)) cells.push_back({tx, ty});
  }
  // A fixed seed, so filling the same place twice gives the same patches.
  constexpr uint32_t kPatchSeed = 0x9a7c4u;
  int painted = 0;
  for (const auto& [tx, ty] : cells) {
    const int terrain = PatchTerrainAt(terrains, patch_mix, tx, ty, kPatchSeed);
    const std::vector<int> spots = SymmetryPoints(tx, ty);
    for (size_t j = 0; j + 1 < spots.size(); j += 2) {
      if (PaintOneTerrain(spots[j], spots[j + 1], 1, ShadedTerrain(terrain, spots[j], spots[j + 1]))) painted++;
    }
  }
  if (painted) Bump();
  return painted;
}

// --------------------------------------------------------- terrain mask

namespace {
int LightOf(int terrain) {
  // The pairs a palette shows as one cell: the mask is about the terrain, and
  // its two drawings are one terrain to somebody masking it.
  const int other = pf_terrain_other_shade(terrain);
  return std::min(terrain, other);
}
}  // namespace

bool Editor::TogglePaintOnlyOver(int terrain) {
  const int key = LightOf(terrain);
  if (paint_only_over.erase(key)) return false;
  paint_only_over.insert(key);
  return true;
}

bool Editor::MaskAllows(int terrain) const {
  return paint_only_over.empty() || paint_only_over.count(LightOf(terrain)) != 0;
}

// ---------------------------------------------------- protected terrain

bool Editor::Protected(int x, int y) const {
  if (protected_count_ == 0 || !map_) return false;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (x < 0 || y < 0 || x >= w || y >= h || protected_.size() != size_t(w) * size_t(h)) return false;
  return protected_[size_t(y) * size_t(w) + size_t(x)] != 0;
}

int Editor::ProtectTerrainSelection(bool on) {
  if (!map_ || terrain_selection_.empty()) return 0;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (protected_.size() != size_t(w) * size_t(h)) protected_.assign(size_t(w) * size_t(h), 0), protected_count_ = 0;
  int changed = 0;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      uint8_t& p = protected_[size_t(y) * size_t(w) + size_t(x)];
      if (!TerrainSelected(x, y) || (p != 0) == on) continue;
      p = on ? 1 : 0;
      protected_count_ += on ? 1 : -1;
      changed++;
    }
  }
  if (protected_count_ == 0) protected_.clear();
  return changed;
}

std::string Editor::ProtectionSettings() const {
  if (!map_ || protected_count_ == 0) return {};
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (protected_.size() != size_t(w) * size_t(h)) return {};
  std::string out = std::to_string(w) + "x" + std::to_string(h) + ":";
  uint8_t run_of = 0;
  int run = 0;
  bool first = true;
  for (uint8_t v : protected_) {
    if ((v != 0) == (run_of != 0)) {
      run++;
      continue;
    }
    out += (first ? "" : ",") + std::to_string(run);
    first = false;
    run_of = v ? 1 : 0;
    run = 1;
  }
  out += (first ? "" : ",") + std::to_string(run);
  return out;
}

void Editor::LoadProtectionSettings(const std::string& text) {
  ClearProtection();
  if (!map_ || text.empty()) return;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  int tw = 0, th = 0;
  const size_t colon = text.find(':');
  if (colon == std::string::npos || std::sscanf(text.c_str(), "%dx%d", &tw, &th) != 2 || tw != w || th != h) return;
  std::vector<uint8_t> mask;
  mask.reserve(size_t(w) * size_t(h));
  std::stringstream runs(text.substr(colon + 1));
  std::string v;
  uint8_t value = 0;
  int count = 0;
  while (std::getline(runs, v, ',')) {
    const long n = std::strtol(v.c_str(), nullptr, 10);
    if (n < 0 || mask.size() + size_t(n) > size_t(w) * size_t(h)) return;
    mask.insert(mask.end(), size_t(n), value);
    if (value) count += int(n);
    value ^= 1;
  }
  if (mask.size() != size_t(w) * size_t(h) || count == 0) return;
  protected_ = std::move(mask);
  protected_count_ = count;
}

Editor::Guard Editor::TakeGuard(bool with_mask) const {
  Guard g;
  if (!map_) return g;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  const bool prot = protected_count_ > 0 && protected_.size() == size_t(w) * size_t(h);
  const bool mask = with_mask && !paint_only_over.empty();
  if (!prot && !mask) return g;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const size_t i = size_t(y) * size_t(w) + size_t(x);
      const int tile = pf_map_tile_at(map_, x, y);
      const bool keep = (prot && protected_[i]) || (mask && !MaskAllows(pf_tile_dominant_terrain(uint16_t(tile))));
      if (!keep) continue;
      g.at.push_back(int(i));
      g.tiles.push_back(uint16_t(tile));
      g.moves.push_back(uint16_t(pf_map_movement_at(map_, x, y)));
    }
  }
  return g;
}

int Editor::KeepGuarded(const Guard& g) {
  if (g.empty() || !map_) return 0;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  std::vector<uint8_t> kept(size_t(w) * size_t(h), 0);
  int restored = 0;
  for (size_t k = 0; k < g.at.size(); k++) {
    const int i = g.at[k], x = i % w, y = i / w;
    if (size_t(i) >= kept.size()) return restored;  // a map of another size: nothing to say
    kept[size_t(i)] = 1;
    if (pf_map_tile_at(map_, x, y) != g.tiles[k]) {
      pf_map_set_tile(map_, x, y, g.tiles[k]);
      MarkPainted(x, y, 1);
      restored++;
    }
    if (pf_map_movement_at(map_, x, y) != g.moves[k]) pf_map_set_movement(map_, x, y, g.moves[k]);
  }
  if (!restored) return 0;
  // The corners a kept tile shares with the tiles round it are the kept
  // tile's: each neighbour that the edit gave other corners there is chosen
  // again from its corners with those put back. A combination no tile draws
  // stays as the edit left it.
  std::vector<std::array<uint8_t, 4>> want(size_t(w) * size_t(h));
  std::vector<uint8_t> touched(size_t(w) * size_t(h), 0);
  auto quad = [&](int x, int y) -> std::array<uint8_t, 4>& {
    const size_t i = size_t(y) * size_t(w) + size_t(x);
    if (!touched[i]) {
      touched[i] = 1;
      pf_tile_quadrants(uint16_t(pf_map_tile_at(map_, x, y)), want[i].data());
      touched[i] = 2;  // read, not yet changed
    }
    return want[i];
  };
  std::vector<int> changed;
  for (size_t k = 0; k < g.at.size(); k++) {
    const int i = g.at[k], x = i % w, y = i / w;
    uint8_t tq[4] = {};
    pf_tile_quadrants(g.tiles[k], tq);
    // Corner (x + cx, y + cy) is quadrant cy * 2 + cx of this tile.
    for (int cy = 0; cy <= 1; cy++) {
      for (int cx = 0; cx <= 1; cx++) {
        const uint8_t t = tq[cy * 2 + cx];
        if (!IsGround(t)) continue;
        const int px = x + cx, py = y + cy;  // the corner
        // The four tiles round it, and which of their quadrants it is.
        const int nx[4] = {px - 1, px, px - 1, px}, ny[4] = {py - 1, py - 1, py, py}, nq[4] = {3, 2, 1, 0};
        for (int n = 0; n < 4; n++) {
          if (nx[n] < 0 || ny[n] < 0 || nx[n] >= w || ny[n] >= h) continue;
          const size_t ni = size_t(ny[n]) * size_t(w) + size_t(nx[n]);
          if (kept[ni]) continue;
          std::array<uint8_t, 4>& q = quad(nx[n], ny[n]);
          if (!IsGround(q[0]) || !IsGround(q[1]) || !IsGround(q[2]) || !IsGround(q[3]) || q[size_t(nq[n])] == t) continue;
          q[size_t(nq[n])] = t;
          if (touched[ni] == 2) touched[ni] = 3, changed.push_back(int(ni));
        }
      }
    }
  }
  for (int ni : changed) {
    const int x = ni % w, y = ni / w;
    const int tile = pf_map_tile_for_corners(map_, want[size_t(ni)].data(), uint32_t(x * 7919 + y * 104729));
    if (tile < 0) continue;
    pf_map_set_tile(map_, x, y, tile);
    pf_map_set_movement(map_, x, y, pf_tile_movement(tile));
    MarkPainted(x, y, 1);
  }
  return restored;
}

// ------------------------------------------------------- path shapes

std::vector<uint8_t> Editor::PolygonMask(const std::vector<double>& xy) const {
  std::vector<uint8_t> in;
  if (!map_) return in;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  in.assign(size_t(w) * size_t(h), 0);
  const size_t n = xy.size() / 2;
  if (n < 3) return in;
  double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
  for (size_t i = 0; i < n; i++) {
    x0 = std::min(x0, xy[2 * i]), x1 = std::max(x1, xy[2 * i]);
    y0 = std::min(y0, xy[2 * i + 1]), y1 = std::max(y1, xy[2 * i + 1]);
  }
  for (int ty = std::max(0, int(y0)); ty <= std::min(h - 1, int(y1)); ty++) {
    for (int tx = std::max(0, int(x0)); tx <= std::min(w - 1, int(x1)); tx++) {
      const double px = tx + 0.5, py = ty + 0.5;
      bool inside = false;
      for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const double ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * j], by = xy[2 * j + 1];
        if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax) inside = !inside;
      }
      if (inside) in[size_t(ty) * size_t(w) + size_t(tx)] = 1;
    }
  }
  return in;
}

std::vector<std::pair<int, int>> Editor::PathCells(ShapeKind kind, const std::vector<double>& xy) {
  std::vector<std::pair<int, int>> out;
  const size_t n = xy.size() / 2;
  if (n == 0) return out;
  std::set<std::pair<int, int>> seen;
  auto add = [&](int x, int y) {
    if (seen.insert({x, y}).second) out.push_back({x, y});
  };
  // The sides: a line from tile to tile, closed back to the first.
  for (size_t i = 0; i < n; i++) {
    const size_t j = (i + 1) % n;
    const int ax = int(std::floor(xy[2 * i])), ay = int(std::floor(xy[2 * i + 1]));
    const int bx = int(std::floor(xy[2 * j])), by = int(std::floor(xy[2 * j + 1]));
    for (const auto& c : ShapeCells(ShapeKind::kLine, ax, ay, bx, by)) add(c.first, c.second);
  }
  if (kind == ShapeKind::kContourFilled || kind == ShapeKind::kPolygonFilled) {
    if (n >= 3) {
      double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
      for (size_t i = 0; i < n; i++) {
        x0 = std::min(x0, xy[2 * i]), x1 = std::max(x1, xy[2 * i]);
        y0 = std::min(y0, xy[2 * i + 1]), y1 = std::max(y1, xy[2 * i + 1]);
      }
      for (int ty = int(std::floor(y0)); ty <= int(std::floor(y1)); ty++) {
        for (int tx = int(std::floor(x0)); tx <= int(std::floor(x1)); tx++) {
          const double px = tx + 0.5, py = ty + 0.5;
          bool inside = false;
          for (size_t i = 0, j = n - 1; i < n; j = i++) {
            const double ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * j], by = xy[2 * j + 1];
            if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax) inside = !inside;
          }
          if (inside) add(tx, ty);
        }
      }
    }
  }
  return out;
}

std::vector<std::pair<int, int>> Editor::ShapeFootprint(ShapeKind kind, const std::vector<double>& xy, bool copies) const {
  std::vector<std::pair<int, int>> out;
  if (!map_ || xy.size() < 2) return out;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  const bool filled = kind == ShapeKind::kContourFilled || kind == ShapeKind::kPolygonFilled;
  std::vector<std::pair<int, int>> stamp{{0, 0}};
  if (!filled && (BrushWidth() > 1 || BrushHeight() > 1)) {
    stamp = BrushOffsets(brush_shape == PF_BRUSH_CIRCLE || brush_shape == PF_BRUSH_SCATTER ? PF_BRUSH_CIRCLE : PF_BRUSH_SQUARE);
  }
  std::vector<uint8_t> mask(size_t(w) * size_t(h), 0);
  for (const auto& [cx, cy] : PathCells(kind, xy)) {
    for (const auto& [dx, dy] : stamp) {
      const int x = cx + dx, y = cy + dy;
      if (x < 0 || y < 0 || x >= w || y >= h) continue;
      if (!copies) {
        mask[size_t(y) * size_t(w) + size_t(x)] = 1;
        continue;
      }
      const std::vector<int> spots = SymmetryPoints(x, y);
      for (size_t j = 0; j + 1 < spots.size(); j += 2)
        if (InBounds(spots[j], spots[j + 1])) mask[size_t(spots[j + 1]) * size_t(w) + size_t(spots[j])] = 1;
    }
  }
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (mask[size_t(y) * size_t(w) + size_t(x)]) out.push_back({x, y});
  return out;
}

Editor::ShapeResult Editor::PaintShape(ShapeKind kind, const std::vector<double>& xy) {
  if (!map_ || stroke_) return {};
  return PaintCells(ShapeName(kind), ShapeFootprint(kind, xy, true));
}

// ------------------------------------------------------------ move tiles

int Editor::MoveBackfillTerrain() const {
  if (!map_ || terrain_selection_.empty()) return PF_TERRAIN_GROUND_LIGHT;
  const TileRect& b = terrain_selection_;
  int count[PF_TERRAIN_UNKNOWN + 1] = {};
  for (int y = b.y - 1; y <= b.y + b.h; y++) {
    for (int x = b.x - 1; x <= b.x + b.w; x++) {
      if (!InBounds(x, y) || TerrainSelected(x, y)) continue;
      bool edge = false;
      for (int dy = -1; dy <= 1 && !edge; dy++)
        for (int dx = -1; dx <= 1 && !edge; dx++) edge = TerrainSelected(x + dx, y + dy);
      if (!edge) continue;
      const int t = pf_tile_dominant_terrain(uint16_t(pf_map_tile_at(map_, x, y)));
      if (IsGround(t)) count[t]++;
    }
  }
  int best = PF_TERRAIN_GROUND_LIGHT;
  for (int t = 0; t <= PF_TERRAIN_MOUNTAIN; t++)
    if (count[t] > count[best]) best = t;
  return best;
}

int Editor::MoveTerrainSelection(int dx, int dy) {
  if (!map_ || terrain_selection_.empty()) {
    last_refusal = "no tiles are selected";
    return -1;
  }
  if (dx == 0 && dy == 0) return 0;
  const TileRect b = terrain_selection_;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (b.x + dx < 0 || b.y + dy < 0 || b.x + b.w + dx > w || b.y + b.h + dy > h) {
    last_refusal = "the tiles would leave the map";
    return -1;
  }
  const std::vector<uint8_t> holes = CopyMaskFor(b, {});
  pf_clipboard* clip = pf_clipboard_copy_masked(map_, b.x, b.y, b.w, b.h, holes.empty() ? nullptr : holes.data(), 1, 0);
  if (!clip) {
    last_refusal = "the tiles could not be lifted";
    return -1;
  }
  const int fill = MoveBackfillTerrain();
  Checkpoint("Move Tiles");
  const Guard guard = TakeGuard(false);
  pre_stranded_ = StrandedNow();
  grouping_ = true;
  // What the tiles leave goes to the ground round them first; then the tiles
  // land as a paste does, so their seam is fitted to where they arrive.
  int moved = 0;
  for (int y = b.y; y < b.y + b.h; y++) {
    for (int x = b.x; x < b.x + b.w; x++) {
      if (!TerrainSelected(x, y)) continue;
      moved++;
      const int sx = x - dx, sy = y - dy;
      const bool covered = sx >= b.x && sy >= b.y && sx < b.x + b.w && sy < b.y + b.h && TerrainSelected(sx, sy);
      if (!covered) PaintOneTerrain(x, y, 1, fill);
    }
  }
  pf_map_paste_ex(map_, clip, b.x + dx, b.y + dy, 1);
  pf_clipboard_free(clip);
  MarkPainted(b.x + dx + b.w / 2, b.y + dy + b.h / 2, std::max(b.w, b.h) + 2);
  KeepGuarded(guard);
  grouping_ = false;
  // The selection goes with its tiles.
  std::vector<uint8_t> shifted(terrain_mask_.size(), 0);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (TerrainSelected(x, y)) shifted[size_t(y + dy) * size_t(w) + size_t(x + dx)] = 1;
  terrain_mask_ = std::move(shifted);
  RebuildTerrainBounds();
  RemoveStrandedUnits();
  pf_map_rebuild_regions(map_);
  last_refusal.clear();
  Bump();
  return moved;
}

// ------------------------------------------------------------ variations

std::vector<int> Editor::TileVariations(int tile) const {
  std::vector<int> out;
  if (tile < 0) return out;
  const int group = tile >> 4;
  for (int v = 0; v < 16; v++) {
    const int t = group << 4 | v;
    if (!tile_drawable || tile_drawable(t)) out.push_back(t);
  }
  return out;
}

bool Editor::StepVariation(int x, int y, int dir) {
  if (!map_ || !InBounds(x, y) || dir == 0 || Protected(x, y)) return false;
  const int tile = pf_map_tile_at(map_, x, y);
  const std::vector<int> vars = TileVariations(tile);
  if (vars.size() < 2) {
    last_refusal = "this tile has no other drawing";
    return false;
  }
  size_t at = 0;
  for (size_t i = 0; i < vars.size(); i++)
    if (vars[i] == tile) at = i;
  const int next = vars[(at + vars.size() + size_t(dir > 0 ? 1 : vars.size() - 1)) % vars.size()];
  Checkpoint("Change Variation");
  for (const SymSpot& s : SymmetrySpots(x, y, 1, 1)) {
    if (!InBounds(s.x, s.y) || Protected(s.x, s.y)) continue;
    const int here = pf_map_tile_at(map_, s.x, s.y);
    // A copy takes the same variation of its own group, where it has one.
    const int want = s.op == kSymIdentity ? next : ((here >> 4) << 4 | (next & 15));
    if (want == here || (s.op != kSymIdentity && tile_drawable && !tile_drawable(want))) continue;
    pf_map_set_tile(map_, s.x, s.y, want);
    MarkPainted(s.x, s.y, 1);
  }
  last_refusal.clear();
  Bump();
  return true;
}

std::vector<int> Editor::SelectionGroups(int max) const {
  std::vector<int> out;
  if (!map_ || terrain_selection_.empty()) return out;
  std::vector<std::pair<int, int>> counts;  // (group, tiles)
  const TileRect& b = terrain_selection_;
  for (int y = b.y; y < b.y + b.h; y++) {
    for (int x = b.x; x < b.x + b.w; x++) {
      if (!TerrainSelected(x, y)) continue;
      const int g = pf_map_tile_at(map_, x, y) >> 4;
      auto it = std::find_if(counts.begin(), counts.end(), [g](const std::pair<int, int>& c) { return c.first == g; });
      if (it == counts.end()) counts.push_back({g, 1});
      else it->second++;
    }
  }
  std::stable_sort(counts.begin(), counts.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b2) { return a.second > b2.second; });
  for (size_t i = 0; i < counts.size() && int(out.size()) < max; i++) out.push_back(counts[i].first);
  return out;
}

int Editor::SetSelectionVariation(int tile) {
  if (!map_ || terrain_selection_.empty() || tile < 0) return 0;
  const int group = tile >> 4;
  std::vector<std::pair<int, int>> spots;  // (x, y) to set, and the variation goes with them
  const TileRect& b = terrain_selection_;
  for (int y = b.y; y < b.y + b.h; y++) {
    for (int x = b.x; x < b.x + b.w; x++) {
      if (!TerrainSelected(x, y) || (pf_map_tile_at(map_, x, y) >> 4) != group) continue;
      for (const SymSpot& s : SymmetrySpots(x, y, 1, 1)) spots.push_back({s.x, s.y});
    }
  }
  int changed = 0;
  bool step = false;
  for (const auto& [x, y] : spots) {
    if (!InBounds(x, y) || Protected(x, y)) continue;
    const int here = pf_map_tile_at(map_, x, y);
    const int want = (here >> 4) == group ? tile : ((here >> 4) << 4 | (tile & 15));
    if (want == here || (tile_drawable && !tile_drawable(want))) continue;
    if (!step) Checkpoint("Change Variation"), step = true;
    pf_map_set_tile(map_, x, y, want);
    MarkPainted(x, y, 1);
    changed++;
  }
  if (changed) Bump();
  return changed;
}

// --------------------------------------------------------- terrain flags

bool Editor::TerrainFlagAt(TerrainFlag flag, int x, int y) const {
  if (!map_ || !InBounds(x, y)) return false;
  const int move = pf_map_movement_at(map_, x, y);
  const uint16_t tile = uint16_t(pf_map_tile_at(map_, x, y));
  uint8_t q[4] = {};
  pf_tile_quadrants(tile, q);
  auto any = [&](int a, int b2) {
    for (uint8_t t : q)
      if (t == a || t == b2) return true;
    return false;
  };
  switch (flag) {
    case TerrainFlag::kWalkable: return move >= 0 && pf_movement_allows(move, PF_DOMAIN_LAND) != 0;
    // Ground first: a building stands on land.
    case TerrainFlag::kBuildable:
      return move >= 0 && pf_movement_allows(move, PF_DOMAIN_LAND) != 0 && pf_movement_allows_building(move) != 0;
    case TerrainFlag::kWater: return any(PF_TERRAIN_WATER_DARK, PF_TERRAIN_WATER_LIGHT);
    case TerrainFlag::kForest: return any(PF_TERRAIN_FOREST, PF_TERRAIN_FOREST);
    case TerrainFlag::kRock: return any(PF_TERRAIN_MOUNTAIN, PF_TERRAIN_MOUNTAIN);
    case TerrainFlag::kWall: {
      const int d = pf_tile_dominant_terrain(tile);
      return d == PF_TERRAIN_WALL_HUMAN || d == PF_TERRAIN_WALL_ORC || any(PF_TERRAIN_WALL_HUMAN, PF_TERRAIN_WALL_ORC);
    }
  }
  return false;
}

// --------------------------------------------------------------- measure

Editor::AreaCount Editor::MeasureArea(const std::vector<uint8_t>& mask) const {
  AreaCount a;
  if (!map_) return a;
  const int w = pf_map_width(map_), h = pf_map_height(map_);
  if (mask.size() != size_t(w) * size_t(h)) return a;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      if (!mask[size_t(y) * size_t(w) + size_t(x)]) continue;
      a.all++;
      if (TerrainFlagAt(TerrainFlag::kWalkable, x, y)) a.walkable++;
      if (TerrainFlagAt(TerrainFlag::kBuildable, x, y)) {
        a.buildable++;
        if (pf_map_unit_at(map_, x, y) < 0) a.clear++;
      }
    }
  }
  return a;
}

double Editor::MeasureLength(double x0, double y0, double x1, double y1) {
  return std::hypot(x1 - x0, y1 - y0);
}

int Editor::MeasureLineTiles(int x0, int y0, int x1, int y1) {
  return std::max(std::abs(x1 - x0), std::abs(y1 - y0)) + 1;
}

}  // namespace pfwin
