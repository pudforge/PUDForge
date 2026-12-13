#include "Symmetry.hpp"

#include <algorithm>

#include "pudforge/pudforge.h"

namespace pfwin {

namespace {

constexpr SymMatrix kMatrices[kSymOpCount] = {
    {1, 0, 0, 1},    // identity
    {0, -1, 1, 0},   // turn 90: east goes south
    {-1, 0, 0, -1},  // turn 180
    {0, 1, -1, 0},   // turn 270
    {-1, 0, 0, 1},   // left-right
    {1, 0, 0, -1},   // top-bottom
    {0, 1, 1, 0},    // diagonal
    {0, -1, -1, 0},  // anti-diagonal
};

int OpOfMatrix(const SymMatrix& m) {
  for (int i = 0; i < kSymOpCount; i++) {
    const SymMatrix& k = kMatrices[i];
    if (k.a == m.a && k.b == m.b && k.c == m.c && k.d == m.d) return i;
  }
  return kSymIdentity;
}

// Halves rounded down, negatives included: a copy off the top-left edge has to stay off it.
int FloorHalf(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }

void Apply(int op, int cx2, int cy2, int px2, int py2, int& qx2, int& qy2) {
  const SymMatrix& m = kMatrices[op];
  const int dx = px2 - cx2, dy = py2 - cy2;
  qx2 = cx2 + m.a * dx + m.b * dy;
  qy2 = cy2 + m.c * dx + m.d * dy;
}

}  // namespace

SymMatrix SymOpMatrix(int op) {
  return op >= 0 && op < kSymOpCount ? kMatrices[op] : kMatrices[kSymIdentity];
}

int SymOpCompose(int first, int then) {
  const SymMatrix f = SymOpMatrix(first), t = SymOpMatrix(then);
  return OpOfMatrix({t.a * f.a + t.b * f.c, t.a * f.b + t.b * f.d,
                     t.c * f.a + t.d * f.c, t.c * f.b + t.d * f.d});
}

bool SymOpSwapsAxes(int op) { return SymOpMatrix(op).a == 0; }

const char* SymOpName(int op) {
  static const char* const kNames[kSymOpCount] = {
      "Source",
      "Turned 90\xC2\xB0",
      "Turned 180\xC2\xB0",
      "Turned 270\xC2\xB0",
      "Mirrored left to right",
      "Mirrored top to bottom",
      "Mirrored across the diagonal",
      "Mirrored across the other diagonal"};
  return op >= 0 && op < kSymOpCount ? kNames[op] : "";
}

std::vector<int> SymmetryGroup(int mirrors, int turns, bool square) {
  std::vector<int> gens;
  if (mirrors & PF_MIRROR_LEFT_RIGHT) gens.push_back(kSymLeftRight);
  if (mirrors & PF_MIRROR_TOP_BOTTOM) gens.push_back(kSymTopBottom);
  if (square && (mirrors & PF_MIRROR_DIAG_NW_SE)) gens.push_back(kSymDiagonal);
  if (square && (mirrors & PF_MIRROR_DIAG_SW_NE)) gens.push_back(kSymAntiDiagonal);
  if (turns == 4 && square) gens.push_back(kSymTurn90);
  else if (turns == 2 || turns == 4) gens.push_back(kSymTurn180);

  // Closed under composition: left-right and top-bottom must also give the half turn they make together.
  bool in[kSymOpCount] = {true};
  for (bool grew = true; grew;) {
    grew = false;
    for (int a = 0; a < kSymOpCount; a++) {
      if (!in[a]) continue;
      for (int g : gens) {
        const int c = SymOpCompose(a, g);
        if (!in[c]) in[c] = grew = true;
      }
    }
  }
  std::vector<int> out;
  for (int i = 0; i < kSymOpCount; i++) {
    if (in[i]) out.push_back(i);
  }
  return out;
}

void SymTransformRect(int op, int cx2, int cy2, int x, int y, int w, int h,
                      int& ox, int& oy, int& ow, int& oh) {
  // In half tiles, where a tile's edges are even and a centre on a tile's middle is odd: one integer grid for both.
  int ax = 0, ay = 0, bx = 0, by = 0;
  Apply(op, cx2, cy2, 2 * x, 2 * y, ax, ay);
  Apply(op, cx2, cy2, 2 * (x + w), 2 * (y + h), bx, by);
  ox = FloorHalf(std::min(ax, bx));
  oy = FloorHalf(std::min(ay, by));
  ow = std::abs(bx - ax) / 2;
  oh = std::abs(by - ay) / 2;
}

void SymTransformCorner(int op, int cx2, int cy2, int cx, int cy, int& ox, int& oy) {
  int qx = 0, qy = 0;
  Apply(op, cx2, cy2, 2 * cx, 2 * cy, qx, qy);
  ox = FloorHalf(qx);
  oy = FloorHalf(qy);
}

void SymClipboardSteps(int op, bool& flip, int& quarter_turns) {
  // Every op is a turn, or a left-right mirror followed by a turn.
  for (int f = 0; f < 2; f++) {
    for (int k = 0; k < 4; k++) {
      int m = f ? kSymLeftRight : kSymIdentity;
      for (int i = 0; i < k; i++) m = SymOpCompose(m, kSymTurn90);
      if (m == op) {
        flip = f != 0;
        quarter_turns = k;
        return;
      }
    }
  }
  flip = false;
  quarter_turns = 0;
}

void SymmetryCentreFor(const std::vector<int>& group, int map_w, int map_h, int& cx2, int& cy2) {
  cx2 = std::max(0, std::min(cx2, 2 * map_w));
  cy2 = std::max(0, std::min(cy2, 2 * map_h));
  const bool swaps = std::any_of(group.begin(), group.end(), SymOpSwapsAxes);
  if (swaps && ((cx2 - cy2) & 1)) cx2 += cx2 > 0 ? -1 : 1;
}

}  // namespace pfwin
