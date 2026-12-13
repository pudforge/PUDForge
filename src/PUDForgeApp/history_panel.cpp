// The undo history as a list: the state the map was opened in, then every step. A click goes there.

#include <algorithm>

#include "list_view.h"
#include "panel.h"
#include "text.h"
#include "theme.h"
#include "ui_text.h"
#include "ui_icons.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// Row 0 is the history's starting point and row i the state after step i - 1, so a row number is a history position:
// the click hands it straight to the core.
class HistoryPanel : public Panel {
public:
    HistoryPanel() {
        add(list_, {});
        list_.label = [this](int i) { return label(i); };
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect row, kit::RowState s) { paintRow(c, i, row, s); };
        // The selection is the current position, so the arrow keys walk the history as a click jumps in it.
        list_.onSelect = [this] {
            const std::vector<int> sel = list_.selection();
            if (sel.empty()) return;
            Editor* e = app().ed();
            if (e && e->GoToHistory(sel.front())) app().mapEdited();
            else refresh();
        };
        list_.setEmptyHint(pfe::tr(L"None"));
        list_.setTip(pfe::tr(L"Click a step to undo or redo the map to it"));
    }
    std::string id() const override { return "history"; }
    std::wstring title() const override { return pfe::tr(L"History"); }
    int icon() const override { return int(UiIcon::Recent); }
    void resized() override { list_.setFrame({0, 0, width(), height()}); }
    void refresh() override {
        Editor* e = app().ed();
        const int n = e ? e->HistoryCount() + 1 : 0;
        list_.setCount(n);
        if (e) {
            const int at = e->HistoryPosition();
            list_.selectOnly(at);
            list_.ensureVisible(at);
        }
        invalidate();
    }

private:
    std::wstring label(int i) const {
        Document* d = app().doc();
        if (!d) return {};
        if (i == 0) return pfe::tr(L"Opened ") + widen(d->name);
        return widen(d->ed->HistoryName(i - 1));
    }

    void paintRow(draw::Canvas& c, int i, draw::Rect row, kit::RowState s) const {
        const kit::Theme& t = kit::theme();
        Editor* e = app().ed();
        // Past the current position the steps are undone: still there to redo, so shown, but dimmed.
        const bool undone = e && i > e->HistoryPosition();
        if (s.selected) {
            c.fill(row, t.sel);
            c.fill({row.left, row.top, row.left + kit::px(2), row.bottom}, t.accent);
        } else if (s.hot) {
            c.fill(row, t.rowHot);
        }
        const draw::Color ink = s.selected ? t.accent : undone ? t.faint : i == 0 ? t.dim : t.text;
        c.text({row.left + kit::px(8), row.top, row.right - kit::px(8), row.bottom}, label(i), ink,
               draw::kLeft | draw::kMiddle | draw::kEllipsis);
        if (s.focused) c.frame(row, t.accent);
    }

    kit::ListView list_;
};

}  // namespace

std::unique_ptr<Panel> makeHistoryPanel() { return std::make_unique<HistoryPanel>(); }

}  // namespace pfapp
