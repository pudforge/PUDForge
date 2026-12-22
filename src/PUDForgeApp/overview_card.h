#pragma once
// The map at a glance (pfe::MapOverview) for the views: one answer a map, kept while the map stays as it is.

#include "app.h"
#include "map_overview.h"

namespace pfapp {

// The overview of the map in front (empty with none). An edit is counted a moment after it, not while a stroke still
// paints: until then the answer is the last one. MainWindow repaints what shows it when the new one is there.
const pfe::MapOverview& currentOverview();
// The map changed in a way the editor's revision does not count (a dialog's Apply): the answer is made again.
void overviewStale();
// The document goes (another can come at its address).
void overviewForget(const Document* d);

// "Ready to play", "2 problems", "Setup: 2 of 4 done": what the status bar says, and its color.
struct Verdict {
    std::wstring text;
    bool setup = false;  // steps are still open and nothing is wrong: work to do, not a warning
    int level = 0;  // 0: ready; 1: something is missing or odd; 2: an error
};
Verdict overviewVerdict(const pfe::MapOverview& o);

// The Inspector's content while nothing is selected.
class OverviewCard : public draw::View {
public:
    void refresh();
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point p) override;
    std::wstring tip(draw::Point p) override;
    std::wstring feedbackName(draw::Point p) override;
    bool sameItem(draw::Point a, draw::Point b) const override { return spotAt(a) == spotAt(b); }

private:
    struct Spot {
        draw::Rect r;
        std::function<void()> run;
        std::wstring tip;
    };
    int spotAt(draw::Point p) const;
    std::vector<Spot> spots_;
    int hot_ = -1, scroll_ = 0, contentH_ = 0;
};

}  // namespace pfapp
