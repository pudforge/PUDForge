#include "work_pill.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "app.h"
#include "button.h"
#include "main_window.h"
#include "progress_bar.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// One pill: the text, the bar and Stop, on a round box in the panel's colors.
class Pill : public draw::View {
public:
    int id = 0;
    std::wstring text;
    std::function<void()> stop;
    kit::ProgressBar bar;
    kit::Button stopButton;

    Pill() {
        add(bar, {});
        stopButton.setText(pfe::tr(L"Stop"));
        stopButton.setTip(pfe::tr(L"Stop the work. Nothing that it made is kept"));
        stopButton.onClick = [this] {
            if (stop) {
                stopButton.setEnabled(false);
                text = pfe::tr(L"Stopping");
                invalidate();
                stop();
            }
        };
        add(stopButton, {});
    }
    static int height100() { return 36; }
    int wantedWidth() const { return kit::px(stop ? 380 : 300); }
    void resized() override {
        const int pad = kit::px(12), bw = stop ? kit::px(64) : 0, bh = kit::px(kit::kButtonH - 4);
        const int barW = kit::px(90);
        const int right = width() - pad - (bw ? bw + kit::px(8) : 0);
        bar.setFrame({right - barW, (height() - kit::px(6)) / 2, right, (height() + kit::px(6)) / 2});
        stopButton.setVisible(bool(stop));
        if (stop) stopButton.setFrame({width() - pad - bw, (height() - bh) / 2, width() - pad, (height() + bh) / 2});
    }
    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.roundBox({0, 0, width(), height()}, t.panel, t.borderStrong, float(height() / 2));
        const int pad = kit::px(14);
        c.text({pad, 0, bar.frame().left - kit::px(10), height()}, text, t.text, draw::kLeft | draw::kMiddle | draw::kEllipsis);
    }
};

std::vector<std::unique_ptr<Pill>>& pills() {
    static std::vector<std::unique_ptr<Pill>> p;
    return p;
}
int gNext = 0;

Pill* find(int id) {
    for (auto& p : pills())
        if (p->id == id) return p.get();
    return nullptr;
}

}  // namespace

int beginWork(const std::wstring& text, std::function<void()> stop) {
    auto p = std::make_unique<Pill>();
    p->id = ++gNext;
    p->text = text;
    p->stop = std::move(stop);
    p->bar.setBusy(true);
    if (app().main) app().main->mapView().add(*p, {});
    pills().push_back(std::move(p));
    workPillsPlace();
    return gNext;
}

void workProgress(int id, int done, int total, const std::wstring& text) {
    Pill* p = find(id);
    if (!p) return;
    if (!text.empty() && p->stopButton.enabled()) p->text = text;
    if (total > 0) {
        p->bar.setBusy(false);
        p->bar.setValue(float(std::clamp(done, 0, total)) / float(total));
    } else {
        p->bar.setBusy(true);
    }
    p->invalidate();
}

void endWork(int id) {
    auto& all = pills();
    for (auto it = all.begin(); it != all.end(); ++it)
        if ((*it)->id == id) {
            if (draw::View* parent = (*it)->parent()) parent->remove(**it), parent->invalidate();
            all.erase(it);
            break;
        }
    workPillsPlace();
}

void workPillsPlace() {
    if (!app().main) return;
    const draw::View& map = app().main->mapView();
    int y = kit::px(12);
    for (auto& p : pills()) {
        const int w = std::min(p->wantedWidth(), std::max(kit::px(120), map.width() - kit::px(24)));
        const int x = (map.width() - w) / 2;
        p->setFrame({x, y, x + w, y + kit::px(Pill::height100())});
        y += kit::px(Pill::height100() + 6);
    }
}

}  // namespace pfapp
