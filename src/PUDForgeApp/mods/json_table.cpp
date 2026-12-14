// A JSON file of the game as a table (RuneFoundry's JSON table; project_tab.h): its keys as a tree, each value with its
// type, a search that keeps the parents of what matches, and an edit of a value written to the project's copy at
// once, as one undo step of the project (DAT-88: overrides are written as they change).

#include <fstream>
#include <sstream>

#include "dialog_kit.h"
#include "main_window.h"
#include "list_view.h"
#include "mods/json_tree.h"
#include "mods/project_tab.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;

namespace {

class JsonTable : public draw::View {
public:
    JsonTable(Document& d, std::string gamePath, const fs::path& file, bool editable) : doc_(d), path_(std::move(gamePath)), editable_(editable) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        ok_ = mods::JsonTree::parse(ss.str(), tree_, error_, !editable);
        if (ok_) tree_.setExpanded(tree_.root(), true);
        find_.setPlaceholder(pfe::tr(L"Search the keys and values"));
        find_.onChange = [this] {
            tree_.setFilter(narrow(find_.text()));
            refresh();
        };
        list_.setColumns({{pfe::tr(L"Key"), 220}, {pfe::tr(L"Value"), 200}, {pfe::tr(L"Type"), 70}});
        list_.cell = [this](int i, size_t k) { return cellOf(i, k); };
        list_.onActivate = [this](int i) { app().later([this, i] { activate(i); }); };
        list_.setEmptyHint(pfe::tr(L"None"));
        if (!ok_) {
            // (a file that is not JSON: why, where the search would be)
            find_.setText(widen(error_));
            find_.setReadOnly(true);
        }
        list_.rowTip = [this](int i) -> std::wstring {
            const int n = nodeAt(i);
            if (n < 0) return {};
            const auto& node = tree_.node(n);
            if (node.kind == mods::JsonTree::Kind::Object || node.kind == mods::JsonTree::Kind::Array) return pfe::tr(L"Double-click to open or close");
            return editable_ ? std::wstring(pfe::tr(L"Double-click to change the value")) : std::wstring(pfe::tr(L"Copy and edit the file to change it"));
        };
        add(find_, {});
        add(list_, {});
        refresh();
    }

    void resized() override {
        const int fh = kit::px(kit::kFieldH);
        find_.setFrame({0, 0, width(), fh});
        list_.setFrame({0, fh + kit::px(8), width(), height()});
    }

private:
    int nodeAt(int row) const {
        const auto& rows = tree_.rows();
        return ok_ && row >= 0 && row < int(rows.size()) ? rows[size_t(row)] : -1;
    }

    std::wstring cellOf(int row, size_t k) const {
        const int n = nodeAt(row);
        if (n < 0) return {};
        const auto& node = tree_.node(n);
        const bool box = node.kind == mods::JsonTree::Kind::Object || node.kind == mods::JsonTree::Kind::Array;
        if (k == 0) {
            const std::wstring mark = box ? (node.expanded ? L"▾ " : L"▸ ") : L"  ";
            return std::wstring(size_t(std::max(0, node.depth - 1)) * 3, L' ') + mark + widen(node.name.empty() ? std::string("(file)") : node.name);
        }
        if (k == 1) return box ? plural(int(node.children.size()), node.kind == mods::JsonTree::Kind::Array ? L"item" : L"key",
                                         node.kind == mods::JsonTree::Kind::Array ? L"items" : L"keys")
                               : widen(node.value);
        return widen(mods::JsonTree::typeLabel(node.kind));
    }

    void refresh() {
        list_.setCount(ok_ ? int(tree_.rows().size()) : 0);
        list_.invalidate();
    }

    void activate(int row) {
        const int n = nodeAt(row);
        if (n < 0) return;
        const auto& node = tree_.node(n);
        if (node.kind == mods::JsonTree::Kind::Object || node.kind == mods::JsonTree::Kind::Array) {
            tree_.toggle(n);
            return refresh();
        }
        if (!editable_) return app().status(pfe::tr(L"Did not change the value: Copy and Edit the file first, the game's own copy stays as it is"), 1);
        const std::string key = node.name;  // (the tree is read again below)
        std::wstring typed = widen(node.value);
        TextPromptOptions o;
        o.ok = pfe::tr(L"Change");
        o.allowEmpty = node.kind == mods::JsonTree::Kind::String;
        if (!promptText(pfe::tr(L"Change a value"), widen(node.name), typed, o)) return;
        if (!tree_.setValue(n, narrow(typed))) {
            const std::wstring en = widen(tree_.node(n).error);
            return app().status(format(pfe::tr(L"Did not change %ls: %ls"), widen(key).c_str(), pfe::tr(en.c_str())), 1);
        }
        // Written at once, as one step of the project's history.
        ProjectTab& t = *doc_.project;
        const std::string text = tree_.text();
        std::string error;
        const bool ok = t.history->record(t.project, "Change " + key + " in " + path_, {path_},
                                          [&] { return t.project.writeOverride(path_, text, error); });
        if (!ok && !error.empty()) return app().status(format(pfe::tr(L"Could not write %ls: %ls"), widen(path_).c_str(), widen(error).c_str()), 2);
        // The table reads what was written, with the same keys open.
        std::vector<int> open;
        for (size_t i = 0; i < tree_.nodeCount(); ++i)
            if (tree_.node(int(i)).expanded) open.push_back(int(i));
        mods::JsonTree again;
        if (mods::JsonTree::parse(text, again, error_, false)) {
            tree_ = std::move(again);
            for (int i : open) tree_.setExpanded(i, true);
            tree_.setFilter(narrow(find_.text()));
        }
        refresh();
        app().status(format(pfe::tr(L"Changed %ls in %ls"), widen(key).c_str(), widen(path_).c_str()));
        if (app().main) app().main->invalidate();
    }

    Document& doc_;
    std::string path_;
    bool editable_ = false, ok_ = false;
    std::string error_;
    mods::JsonTree tree_;
    kit::TextField find_;
    kit::ListView list_;
};

}  // namespace

std::unique_ptr<draw::View> makeJsonTable(Document& d, const std::string& gamePath, const fs::path& file, bool editable) {
    return std::make_unique<JsonTable>(d, gamePath, file, editable);
}

}  // namespace pfapp
