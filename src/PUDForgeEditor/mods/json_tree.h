#pragma once

// A game .json file as a tree to look at and edit (RuneFoundry's JsonTable), for the Files workspace.
//
// The game's sprite atlases and tables are JSON that the game parses with fixed types: a width written back as "64"
// instead of 64 makes the file unreadable to it. So an edit keeps the value's type, or is refused with the reason on
// the row. Only the edited values change in the text: every other byte (spacing, key order, number spelling) stays as
// the file had it, so an override differs from the stock file only where the author changed it.
//
// The tree starts collapsed: the game's largest file has tens of thousands of values, and showing it costs one screen.
// The filter shows the rows whose name or value holds the text, with their parents, without opening anything: closing
// the filter leaves the tree as it was.

#include <string>
#include <string_view>
#include <vector>

namespace pfe::mods {

class JsonTree {
  public:
    enum class Kind { Object, Array, String, Number, Bool, Null };
    struct Node {
        std::string name;   // the key; in an array "[n]"; the root's is empty
        Kind kind = Kind::Null;
        std::string value;  // a leaf's value as text (a string decoded); a container's is empty
        int depth = 0;      // the root is 0, a top-level key 1
        int parent = -1;
        std::vector<int> children;
        bool expanded = false;
        bool readOnly = false;
        std::string error;  // why the last edit was refused (empty: it was not)
        // (where the value is in the text: an edit replaces exactly this)
        size_t start = 0, length = 0;
        std::string written;  // the edited value's JSON text; empty: not edited
    };

    // False with `error` when the text is not JSON. `readOnly`: a stock file the mod does not own yet; every edit is
    // refused.
    static bool parse(std::string_view text, JsonTree& out, std::string& error, bool readOnly = false);

    bool readOnly() const { return readOnly_; }
    int root() const { return 0; }
    const Node& node(int i) const { return nodes_[size_t(i)]; }
    // Every value in the file, the root too.
    size_t nodeCount() const { return nodes_.size(); }
    // A child by its key (or "[n]"); -1 when there is none.
    int child(int parent, std::string_view name) const;

    // The rows to show, top down: the open part of the tree, or while a filter is set, the matches and their parents.
    const std::vector<int>& rows() const { return rows_; }
    void toggle(int i) { setExpanded(i, !nodes_[size_t(i)].expanded); }
    void setExpanded(int i, bool open);
    void collapseAll();
    // Case does not matter; empty: no filter.
    void setFilter(std::string filter);
    const std::string& filter() const { return filter_; }

    // Sets a leaf's value from what was typed. A string takes any text; a number only a JSON number; a boolean only
    // true or false; null and containers nothing. False: refused, with the reason in the node's error and the value as
    // it was.
    bool setValue(int i, const std::string& typed);
    bool edited() const { return edited_; }
    // The document with the edits.
    std::string text() const;

    // The kind as a row shows it: nothing for a string (the common case), else "number", "boolean", "null", "object",
    // "array".
    static const char* typeLabel(Kind kind);

  private:
    void rebuildRows();
    void addRows(int i, std::vector<int>& out) const;
    bool matches(int i) const;

    std::string source_;
    std::vector<Node> nodes_;
    std::vector<int> rows_;
    std::vector<char> shownByFilter_;  // (per node, while a filter is set: it or a child matches)
    std::string filter_;
    bool readOnly_ = false, edited_ = false;
};

}  // namespace pfe::mods
