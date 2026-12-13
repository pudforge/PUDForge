// The map view's camera (PUDForgeEditor/map_camera.h): StarDraft's wheel zoom at the mouse, the zoom's limits, the
// clamp half a view past each edge, the fit and the glides.

#include "harness.hpp"

#include "../PUDForgeEditor/map_camera.h"

#include <cmath>

TEST_GROUP("camera")

namespace {

pfe::MapCamera camera(int mapW = 128, int mapH = 128, int viewW = 1000, int viewH = 700, double dpr = 1) {
    pfe::MapCamera c;
    c.setMap(mapW, mapH);
    c.setViewport(viewW, viewH, dpr);
    c.smoothZoom = c.smoothPan = false;
    c.setView(1, mapW / 2.0, mapH / 2.0);
    return c;
}

bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

}  // namespace

TEST(the_wheel_zooms_at_the_mouse_and_the_point_under_it_stays) {
    pfe::MapCamera c = camera();
    double fx0 = 0, fy0 = 0;
    c.mapPoint(300, 200, fx0, fy0);
    for (int notch : {1, 1, 1, -1, 2, -5}) {
        c.zoomAt(std::pow(pfe::MapCamera::kNotch, notch), 300, 200);
        double fx = 0, fy = 0;
        c.mapPoint(300, 200, fx, fy);
        CHECK(near(fx, fx0));
        CHECK(near(fy, fy0));
    }
    // A notch is 1.2 times; notches in and out again come back to the same zoom.
    pfe::MapCamera d = camera();
    d.zoomAt(1.2, 500, 350);
    CHECK(near(d.zoom(), 1.2));
    CHECK_EQ(d.tilePx(), 38);  // (38.4: a tile is a whole number of pixels)
    d.zoomAt(1.2, 500, 350), d.zoomAt(1 / 1.2, 500, 350), d.zoomAt(1 / 1.2, 500, 350);
    CHECK(near(d.zoom(), 1));
}

TEST(the_zoom_stays_between_a_sixteenth_and_sixteen_times) {
    pfe::MapCamera c = camera();
    for (int i = 0; i < 100; ++i) c.zoomAt(1.2, 10, 10);
    CHECK(near(c.zoom(), pfe::MapCamera::kMaxZoom));
    CHECK_EQ(c.tilePx(), 512);
    for (int i = 0; i < 200; ++i) c.zoomAt(1 / 1.2, 10, 10);
    CHECK(near(c.zoom(), pfe::MapCamera::kMinZoom));
    CHECK_EQ(c.tilePx(), 2);
    // The display's scale: zoom 1 is 32 pixels a tile times the scale.
    pfe::MapCamera hi = camera(128, 128, 1000, 700, 2);
    CHECK_EQ(hi.tilePx(), 64);
}

TEST(the_camera_goes_at_most_half_a_view_past_each_edge) {
    pfe::MapCamera c = camera(128, 128, 640, 480);  // at zoom 1: 20 x 15 tiles
    c.setScroll(-100, -100);
    CHECK(near(c.x(), -10));
    CHECK(near(c.y(), -7.5));
    c.setScroll(1000, 1000);
    CHECK(near(c.x(), 128 - 10));
    CHECK(near(c.y(), 128 - 7.5));
    // A pan past the edge stops there too.
    c.panBy(-100000, 0);
    CHECK(near(c.x(), 128 - 10));
}

TEST(a_map_smaller_than_the_view_keeps_its_middle_in_the_view) {
    pfe::MapCamera c = camera(16, 16, 1000, 700);  // 512 x 512 pixels in a 1000 x 700 view
    c.setScroll(-100, -100);
    CHECK(near(c.x(), 8 - 1000 / 32.0));  // the map's middle at the view's right edge
    CHECK(near(c.y(), 8 - 700 / 32.0));
    c.setScroll(100, 100);
    CHECK(near(c.x(), 8));                // ... and at its left edge
    CHECK(near(c.y(), 8));
    // Resize Map's frame past the edge widens the box.
    pfe::MapCamera r = camera(128, 128, 640, 480);
    r.setExtraBox(-64, -64, 192, 192);
    r.setScroll(-100, -100);
    CHECK(near(r.x(), -64 - 10));
}

TEST(fit_shows_the_whole_map_in_the_middle_at_most_four_times) {
    pfe::MapCamera c = camera(128, 128, 1000, 700);
    CHECK(c.fit());
    CHECK(c.fitted());
    CHECK(c.tilePx() * 128 <= 700);
    CHECK_EQ(c.tilePx(), 5);
    CHECK(near(c.centreX(), 64));
    CHECK(near(c.centreY(), 64));
    pfe::MapCamera small = camera(16, 16, 4000, 4000);
    CHECK(small.fit());
    CHECK(near(small.zoom(), pfe::MapCamera::kFitMost));
    // No size yet: nothing to fit (the host fits when the view has one).
    pfe::MapCamera none;
    none.setMap(64, 64);
    CHECK(!none.fit());
    // Any move after it is a zoom somebody chose, not a fit.
    c.zoomAt(1.2, 0, 0);
    CHECK(!c.fitted());
}

TEST(the_smooth_zoom_glides_to_its_goal_and_more_notches_move_it) {
    pfe::MapCamera c = camera();
    c.smoothZoom = true;
    double fx0 = 0, fy0 = 0;
    c.mapPoint(200, 100, fx0, fy0);
    c.zoomGlide(1.2, 200, 100);
    c.zoomGlide(1.2, 200, 100);  // a second notch during the glide: the goal goes on
    CHECK(near(c.zoomGoal(), 1.44));
    CHECK(near(c.zoom(), 1));    // nothing moved yet
    double t = 0;
    while (c.step(1.0 / 60) && t < 1) t += 1.0 / 60;
    CHECK(!c.gliding());
    CHECK(near(c.zoom(), 1.44));
    CHECK(t < 0.25);             // about a tenth of a second
    double fx = 0, fy = 0;
    c.mapPoint(200, 100, fx, fy);
    CHECK(near(fx, fx0, 1e-6));
    CHECK(near(fy, fy0, 1e-6));
    // A pan during the glide stops it.
    c.zoomGlide(1.2, 200, 100);
    c.step(1.0 / 60);
    c.panBy(10, 0);
    CHECK(!c.gliding());
    // Off (a snapshot, a test): at the goal at once.
    c.smoothZoom = false;
    const double z = c.zoom();
    c.zoomGlide(1.25, 500, 350);
    CHECK(near(c.zoom(), z * 1.25));
}

TEST(a_jump_glides_there_in_about_a_fifth_of_a_second) {
    pfe::MapCamera c = camera();
    c.smoothPan = true;
    c.glideTo(2, 20, 30);
    double t = 0;
    while (c.step(1.0 / 60) && t < 1) t += 1.0 / 60;
    CHECK(t > 0.15 && t < 0.3);
    CHECK(near(c.zoom(), 2));
    CHECK(near(c.centreX(), 20, 1e-6));
    CHECK(near(c.centreY(), 30, 1e-6));
    // The wheel during a jump stops it; the zoom goes on from where the view is.
    c.glideTo(1, 64, 64);
    c.step(1.0 / 60);
    c.zoomAt(1.2, 10, 10);
    CHECK(!c.gliding());
}

TEST(the_middle_button_pans_toward_the_mouse_past_a_still_zone) {
    pfe::MapCamera c = camera();
    const double x0 = c.x();
    CHECK(!c.middlePan(8, 0, 0.1));  // inside the 8 pixels: still
    CHECK(c.middlePan(108, 0, 0.1)); // 100 px past it: 600 px a second, 60 px in a tenth
    CHECK(near(c.x() - x0, 60 / 32.0));
}

TEST(the_smart_zoom_goes_in_two_times_and_back) {
    pfe::MapCamera c = camera();
    c.smartZoom(100, 100);
    CHECK(near(c.zoom(), 2));
    c.smartZoom(100, 100);
    CHECK(near(c.zoom(), 1));
}

TEST(tiles_corners_and_the_region_follow_the_camera) {
    pfe::MapCamera c = camera(64, 64, 640, 480);
    c.setScroll(-2, 3);
    int tx = 0, ty = 0;
    CHECK(!c.tileAt(10, 10, tx, ty));  // left of the map
    CHECK(c.tileAt(64 + 5, 5, tx, ty));
    CHECK_EQ(tx, 0);
    CHECK_EQ(ty, 3);
    int ox = 0, oy = 0;
    c.origin(ox, oy);
    CHECK_EQ(ox, 64);
    CHECK_EQ(oy, -96);
    int x0, y0, cols, rows;
    c.region(x0, y0, cols, rows);
    CHECK_EQ(x0, 0);
    CHECK_EQ(cols, 18);
    CHECK_EQ(y0, 3);
    CHECK_EQ(rows, 15);
    int cx = 0, cy = 0;
    CHECK(c.cornerAt(64 + 20, 0, cx, cy));
    CHECK_EQ(cx, 1);
}
