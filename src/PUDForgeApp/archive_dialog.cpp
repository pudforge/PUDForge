// File > Open from an Archive. The campaign maps ship inside War2Dat.mpq and nowhere else: they are not files on
// disk. The list is every .pud the archive holds, filtered by typing, because an archive holds hundreds of entries and
// only a few dozen of them are maps.

#include <filesystem>
#include <fstream>
#include <iterator>

#include "app_commands.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "list_view.h"
#include "text.h"
#include "text_field.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;

namespace {

// ASCII lowercase: entry names are paths the game wrote, so a locale-aware fold would be the wrong tool.
std::string lowered(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool isMapName(const std::string& n) { return n.size() >= 4 && lowered(n.substr(n.size() - 4)) == ".pud"; }

// War2Dat.mpq in the game's data folder, whatever its case (a Linux copy of a CD keeps the CD's).
std::string findArchive() {
    namespace fs = std::filesystem;
    const std::string folder = app().data.folder();
    if (folder.empty()) return {};
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(pathOf(folder), ec))
        if (lowered(utf8Of(e.path().filename())) == "war2dat.mpq") return utf8Of(e.path());
    return {};
}

std::vector<uint8_t> readAll(const std::string& path) {
    std::ifstream in(pathOf(path), std::ios::binary);
    return in ? std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {}) : std::vector<uint8_t>{};
}

std::string nameOf(const std::string& entry) {
    const size_t slash = entry.find_last_of("\\/");
    return slash == std::string::npos ? entry : entry.substr(slash + 1);
}

// An archive read whole: the core's reader wants bytes, and even War2Dat is only a few tens of megabytes.
struct Archive {
    std::vector<uint8_t> bytes;
    pf_mpq* mpq = nullptr;
    std::vector<std::string> maps;
    ~Archive() {
        if (mpq) pf_mpq_free(mpq);
    }
    // Empty: it opened and holds maps; else what went wrong.
    std::wstring open(const std::string& path) {
        if (mpq) pf_mpq_free(mpq), mpq = nullptr;
        maps.clear();
        bytes = readAll(path);
        if (bytes.empty()) return format(pfe::tr(L"Could not read %ls."), widen(path).c_str());
        mpq = pf_mpq_open_memory(bytes.data(), bytes.size(), nullptr);
        if (!mpq) return pfe::tr(L"That file is not an archive PUDForge can read.");
        for (int i = 0, n = pf_mpq_file_count(mpq); i < n; ++i)
            if (const char* e = pf_mpq_file_name(mpq, i); e && isMapName(e)) maps.push_back(e);
        return maps.empty() ? pfe::tr(L"That archive holds no maps.") : L"";
    }
};

}  // namespace

void showOpenFromArchive() {
    Archive archive;
    std::string path = findArchive();
    std::wstring why = path.empty() ? L"" : archive.open(path);
    // Asked for only when the game's own archive is not there, or is not one: that is where the campaign maps are.
    if (path.empty() || !why.empty()) {
        path = openFileDialog({{"Warcraft II archives (*.mpq)", "mpq;MPQ"}, {"All files", "*"}}, app().data.folder());
        if (path.empty()) return;
        why = archive.open(path);
        if (!why.empty()) return app().status(why, 1);
    }

    std::vector<int> rows;  // indices into archive.maps, after the filter
    kit::TextField find;
    find.setPlaceholder(pfe::tr(L"Find a map"));
    kit::ListView list;
    kit::Label note;
    note.setTone(kit::LabelTone::Dim);
    kit::Dialog d;
    enum { kCancel = 0, kOpen = 1, kBrowse = 2 };

    auto refresh = [&] {
        const std::string needle = lowered(narrow(find.text()));
        rows.clear();
        for (int i = 0; i < int(archive.maps.size()); ++i)
            if (needle.empty() || lowered(archive.maps[size_t(i)]).find(needle) != std::string::npos) rows.push_back(i);
        list.setCount(int(rows.size()));
        list.setScrollTop(0);
        if (!rows.empty()) list.selectOnly(0);
        note.setText(plural(int(rows.size()), L"map", L"maps") + L" in " + widen(nameOf(path)));
        d.setEnabledFor(kOpen, !rows.empty());
    };
    list.label = [&](int i) { return widen(archive.maps[size_t(rows[size_t(i)])]); };
    list.onActivate = [&](int) { d.close(kOpen); };
    list.onSelect = [&] { d.setEnabledFor(kOpen, list.cursor() >= 0); };
    find.onChange = refresh;
    find.onEnter = [&] {
        if (!rows.empty()) d.close(kOpen);
    };

    Pane pane;
    pane.add(find, {});
    pane.add(list, {});
    pane.add(note, {});
    pane.place = [&](Pane& p) {
        const int fh = kit::px(kit::kFieldH), g = kit::px(8), nh = kit::px(20);
        find.setFrame({0, 0, p.width(), fh});
        list.setFrame({0, fh + g, p.width(), p.height() - nh - g});
        note.setFrame({0, p.height() - nh, p.width(), p.height()});
    };
    d.setContent(pane);
    d.setButtons({{pfe::tr(L"Browse\x2026"), kBrowse, false, false, true, 0, true}, {pfe::tr(L"Open"), kOpen, true}, {pfe::tr(L"Cancel"), kCancel, false, true}});
    d.stepped = [&](int) {
        const std::string other = openFileDialog({{"Warcraft II archives (*.mpq)", "mpq;MPQ"}, {"All files", "*"}}, app().data.folder());
        if (other.empty()) return;
        Archive next;
        if (const std::wstring w = next.open(other); !w.empty()) return message(pfe::tr(L"Open from archive"), w, true);
        std::swap(archive.bytes, next.bytes), std::swap(archive.mpq, next.mpq), std::swap(archive.maps, next.maps);
        path = other;
        find.setText({});
        refresh();
    };
    refresh();
    d.setFirstFocus(&find);
    if (runDialog(d, L"Open from archive", kit::px(420), kit::px(420)) != kOpen) return;
    const int row = list.cursor() >= 0 ? list.cursor() : 0;
    if (row >= int(rows.size())) return;
    const std::string& entry = archive.maps[size_t(rows[size_t(row)])];
    size_t len = 0;
    uint8_t* payload = pf_mpq_read(archive.mpq, entry.c_str(), &len);
    if (!payload) return app().status(format(pfe::tr(L"Could not read %ls from the archive"), widen(entry).c_str()), 2);
    const std::vector<uint8_t> bytes(payload, payload + len);
    pf_buffer_free(payload);
    // The name inside the archive, not a path: there is no file on disk, so Save asks where.
    if (app().openBytes(bytes, nameOf(entry))) app().status(format(pfe::tr(L"Opened %ls from the archive"), widen(nameOf(entry)).c_str()));
}

}  // namespace pfapp
