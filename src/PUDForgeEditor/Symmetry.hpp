// The symmetry group an edit is repeated under: mirrors and turns about a centre, on Warcraft II's square grid.
//
// Window-free and map-free, so the arithmetic is tested on its own. The Editor holds the settings (which mirrors,
// how many turns, the centre, which copies are on) and asks this what they mean.
//
// The eight ways a square lies on itself are a closed set (the dihedral group of order 8), so any mix of mirrors and
// turns generates a subset of these eight and never anything else. Naming them, rather than keeping matrices, is what
// lets a per-copy setting outlive a change of the mix: "the copy turned 180°" is the same copy whether it came from a
// half turn or from two mirrors.

#pragma once

#include <vector>

namespace pfwin {

/// One way to lay the map on itself. The order is the order copies are listed in, and the numbers are saved in user
/// settings, so they never change.
enum SymOp {
  kSymIdentity = 0,
  kSymTurn90 = 1,         ///< clockwise on screen
  kSymTurn180 = 2,
  kSymTurn270 = 3,
  kSymLeftRight = 4,      ///< across the vertical axis
  kSymTopBottom = 5,      ///< across the horizontal axis
  kSymDiagonal = 6,       ///< across the NW-SE diagonal (x and y swap)
  kSymAntiDiagonal = 7,   ///< across the SW-NE diagonal
  kSymOpCount = 8
};

/// (x, y) -> (a x + b y, c x + d y), screen axes (y grows down), about the centre.
struct SymMatrix {
  int a, b, c, d;
};

SymMatrix SymOpMatrix(int op);
/// The op that is `first` followed by `then`.
int SymOpCompose(int first, int then);
/// Whether the op swaps the map's axes, which is what needs a square map: on any other a copy would be another shape.
bool SymOpSwapsAxes(int op);
/// "Turned 90°", "Mirrored left to right": what a copy is called in the options window.
const char *SymOpName(int op);

/// Every op the mirrors (pf_mirror flags) and turns (1, 2 or 4) generate, identity first, in SymOp order.
///
/// On a map that is not square the ops that swap axes are left out: the diagonals as they always were, and a quarter
/// turn falls back to the half turn it contains.
std::vector<int> SymmetryGroup(int mirrors, int turns, bool square);

/// A tile footprint at (x, y) of w x h, laid by `op` about the centre (cx2, cy2) in half tiles. Writes the top-left
/// and size of the result. The centre must give whole tiles: both halves, or both whole, when `op` swaps axes — see
/// SymmetryCentreFor.
void SymTransformRect(int op, int cx2, int cy2, int x, int y, int w, int h, int &ox, int &oy, int &ow, int &oh);

/// A corner of the grid (0..width inclusive) laid the same way.
void SymTransformCorner(int op, int cx2, int cy2, int cx, int cy, int &ox, int &oy);

/// How to make a clipboard fragment into its copy under `op`: mirror it left to right first when `flip`, then turn it
/// clockwise `quarter_turns` times (pf_clipboard_flip, pf_clipboard_rotate).
void SymClipboardSteps(int op, bool &flip, int &quarter_turns);

/// The centre the group actually turns about.
///
/// A copy that swaps axes takes the centre's x into y, so when one of them is on a tile's middle and the other on its
/// edge every copy lands half a tile off the grid. Snapping x to y's half makes it whole again; nothing changes when
/// the group swaps nothing.
void SymmetryCentreFor(const std::vector<int> &group, int map_w, int map_h, int &cx2, int &cy2);

}  // namespace pfwin
