// File > New Mod Project: the New page over the start page (StarDraft's SHL-73 to SHL-75, PRJ-84, PRJ-86): the name,
// where, the mod's id and author, what to start from, and the folder it will make with each file and what it is.
// Create is gray while there is a problem, which shows at the left of the bottom bar. Starting from a RuneFoundry
// project or a .w2mod goes on in the import wizard, with the name and the place chosen here.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>

#include "button.h"
#include "check_box.h"
#include "dialogs.h"
#include "main_window.h"
#include "mods/path_safety.h"
#include "mods/project_tab.h"
#include "start_page.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

// Where new projects go first: the user's Documents, in a folder of PUDForge's (the last place after that).
std::string defaultLocation() {
    if (const char* shot = app().settingsOff ? std::getenv("PUDFORGE_NEW_LOCATION") : nullptr) return shot;
    if (std::string last = app().text("Mods/ProjectFolder"); !last.empty()) return last;
    const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    return docs ? utf8Of(pathOf(docs) / "PUDForge Mods") : std::string();
}

constexpr int kLabelW = 130, kRowH = 36, kColW = 760, kTitleH = 64, kBarH = 56;

class NewProjectPage : public draw::View {
public:
    explicit NewProjectPage(int start)
        : empty_(pfe::tr(L"Empty"), from_, start == 0), project_(pfe::tr(L"A RuneFoundry project (.w2proj)"), from_, start == 1),
          package_(pfe::tr(L"A mod (.w2mod)"), from_, start == 2) {
        name_.setPlaceholder(pfe::tr(L"My Mod"));
        name_.setTip(pfe::tr(L"The mod's name, also used for the project's folder and file"));
        location_.setText(widen(defaultLocation()));
        location_.setTip(pfe::tr(L"The folder the project's folder is made in"));
        id_.setTip(pfe::tr(L"The mod's id in lower-case letters, digits and dashes, or empty to use the name"));
        author_.setText(widen(app().text("Mods/Author")));
        author_.setTip(pfe::tr(L"Who made the mod"));
        source_.setTip(pfe::tr(L"The project or the mod to start from (it is only read)"));
        for (kit::TextField* f : {&name_, &location_, &id_, &author_, &source_}) {
            f->onChange = [this] { refresh(); };
            f->onEnter = [this] { app().later([this] { create(); }); };
            f->onEscape = [] { app().later([] { closeNewProjectPage(); }); };
            add(*f, {});
        }
        browse_.setText(pfe::tr(L"Browse\x2026"));
        browse_.setTip(pfe::tr(L"Select the folder the project's folder is made in"));
        browse_.onClick = [this] {
            app().later([this] {
                const std::string f = pickFolder(narrow(location_.text()));
                if (!f.empty()) location_.setText(widen(f)), refresh();
            });
        };
        sourceBrowse_.setText(pfe::tr(L"Browse\x2026"));
        sourceBrowse_.setTip(pfe::tr(L"Select the project or the mod to start from"));
        sourceBrowse_.onClick = [this] { app().later([this] { chooseSource(); }); };
        add(browse_, {});
        add(sourceBrowse_, {});
        from_.onChange = [this](kit::RadioButton&) { refresh(); };
        for (kit::RadioButton* r : {&empty_, &project_, &package_}) add(*r, {});
        cancel_.setText(pfe::tr(L"Cancel"));
        cancel_.onClick = [] { app().later([] { closeNewProjectPage(); }); };
        create_.setTone(kit::Tone::Primary);
        create_.onClick = [this] { app().later([this] { create(); }); };
        add(cancel_, {});
        add(create_, {});
        // (a snapshot's name: the headless checks of the page)
        if (const char* shot = app().settingsOff ? std::getenv("PUDFORGE_NEW_NAME") : nullptr) name_.setText(widen(shot));
        refresh();
    }

    bool focusable() const override { return false; }
    void resized() override { place(); }

    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) {
            app().later([] { closeNewProjectPage(); });
            return true;
        }
        return false;
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.bg);
        const int x1 = colLeft(), x2 = x1 + colWidth();
        {
            const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(22), false, false, false, 600}));
            c.text({x1, 0, x2, kit::px(kTitleH)}, pfe::tr(L"New mod project for Warcraft II Remastered"), t.text, draw::kMiddle);
            c.setFont(was);
        }
        const wchar_t* labels[] = {L"Name", L"Location", L"Id", L"Author", L"Start from"};
        for (int i = 0; i < 5; ++i) {
            const int y = rowTop(i);
            c.text({x1, y, x1 + kit::px(kLabelW) - kit::px(8), y + kit::px(kRowH)}, pfe::tr(labels[i]), t.dim, draw::kMiddle);
        }
        if (source_.visible()) {
            const int y = source_.frame().top;
            c.text({x1, y, x1 + kit::px(kLabelW) - kit::px(8), source_.frame().bottom}, pfe::tr(L"Source"), t.dim, draw::kMiddle);
        }
        // What Create makes (PRJ-86): the folder, each file and what it is.
        int y = planTop();
        {
            const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true}));
            c.text({x1, y, x2, y + kit::px(28)}, pfe::tr(L"What Create makes"), t.text, draw::kMiddle);
            c.setFont(was);
        }
        y += kit::px(30);
        c.fill({x1, y - 1, x2, y}, t.border);
        y += kit::px(6);
        const int lineH = kit::px(26), is = kit::px(16);
        if (plan_.files.empty()) {
            c.text({x1 + kit::px(8), y, x2, y + lineH}, pfe::tr(L"None"), t.dim, draw::kMiddle);
        }
        const std::wstring root = widen(utf8Of(plan_.folder.parent_path()));
        if (!plan_.files.empty()) {
            c.text({x1 + kit::px(8), y, x2, y + lineH}, format(pfe::tr(L"In %ls"), root.c_str()), t.dim, draw::kMiddle | draw::kPathEllipsis);
            y += lineH;
        }
        for (const mods::PlannedFile& f : plan_.files) {
            const int depth = int(std::count(f.path.begin(), f.path.end(), '/')) - (f.folder && !f.path.empty() && f.path.back() == '/' ? 1 : 0);
            const int x = x1 + kit::px(8) + depth * kit::px(20);
            c.icon({x, y + (lineH - is) / 2, x + is, y + (lineH - is) / 2 + is}, int(f.folder ? UiIcon::Folder : UiIcon::New), t.dim, is);
            const std::wstring name = widen(utf8Of(pathOf(f.path).filename().empty() ? pathOf(f.path).parent_path().filename() : pathOf(f.path).filename()));
            const int nameW = std::min(c.measure(name), kit::px(300));
            c.text({x + is + kit::px(8), y, x + is + kit::px(8) + nameW, y + lineH}, name, t.text, draw::kMiddle | draw::kEllipsis);
            c.text({x + is + kit::px(24) + nameW, y, x2, y + lineH}, trText(f.what), t.dim, draw::kMiddle | draw::kEllipsis);
            y += lineH;
        }
        // The bar: the problem at the left, Cancel and Create at the right (SHL-75).
        const int barTop = height() - kit::px(kBarH);
        c.fill({0, barTop, width(), barTop + 1}, t.border);
        if (!problem_.empty()) {
            const int ws = kit::px(16);
            c.icon({x1, barTop + (kit::px(kBarH) - ws) / 2, x1 + ws, barTop + (kit::px(kBarH) + ws) / 2}, int(UiIcon::Warning), t.warn, ws);
            c.text({x1 + ws + kit::px(8), barTop, create_.frame().left - kit::px(2 * kit::kButtonMinW), height()}, problem_, t.warn,
                   draw::kMiddle | draw::kEllipsis);
        }
    }

    void focusFirst() { name_.focus(); }

private:
    int colWidth() const { return std::min(width() - 2 * kit::px(32), kit::px(kColW)); }
    int colLeft() const { return std::max(kit::px(32), (width() - colWidth()) / 2); }
    int rowTop(int i) const { return kit::px(kTitleH) + kit::px(8) + i * kit::px(kRowH); }
    int planTop() const { return source_.visible() ? source_.frame().bottom + kit::px(24) : rowTop(6) + kit::px(16); }
    int start() const { return project_.on() ? 1 : package_.on() ? 2 : 0; }

    mods::NewProjectChoice choice() const {
        mods::NewProjectChoice c;
        c.name = narrow(name_.text());
        c.id = narrow(id_.text());
        c.author = narrow(author_.text());
        c.location = pathOf(narrow(location_.text()));
        return c;
    }

    void refresh() {
        const bool importing = start() != 0;
        source_.setVisible(importing);
        sourceBrowse_.setVisible(importing);
        id_.setPlaceholder(widen(mods::suggestModId(narrow(name_.text()))));
        plan_ = mods::planNewProject(choice());
        std::string problem = plan_.problem;
        if (problem.empty() && narrow(location_.text()).empty()) problem = "Choose where the project goes";
        if (problem.empty() && importing && source_.text().empty())
            problem = start() == 1 ? "Choose the RuneFoundry project to start from" : "Choose the .w2mod to start from";
        problem_ = trText(problem);
        create_.setText(importing ? pfe::tr(L"Next") : pfe::tr(L"Create"));
        create_.setEnabled(problem.empty());
        create_.setTip(problem_);
        place();
        invalidate();
    }

    void chooseSource() {
        static const std::vector<FileFilter> projects = {{"RuneFoundry projects (*.w2proj)", "w2proj"}, {"All files", "*"}};
        static const std::vector<FileFilter> packages = {{"Warcraft II mods (*.w2mod)", "w2mod"}, {"All files", "*"}};
        const std::string f = openFileDialog(start() == 1 ? projects : packages);
        if (f.empty()) return;
        source_.setText(widen(f));
        if (name_.text().empty()) {
            mods::ImportScan scan;
            std::string error;
            if (mods::scanImport(pathOf(f), scan, error)) name_.setText(widen(scan.name));
        }
        refresh();
    }

    void create() {
        refresh();
        if (!create_.enabled()) return;
        const mods::NewProjectChoice c = choice();
        if (!app().settingsOff) {
            app().setText("Mods/ProjectFolder", utf8Of(c.location));
            if (!c.author.empty()) app().setText("Mods/Author", c.author);
        }
        if (start() != 0) {
            const std::string source = narrow(source_.text());
            closeNewProjectPage();
            showImportWizard(source, &c);
            return;
        }
        mods::ModProject project;
        std::string error;
        if (!mods::createNewProject(c, project, error)) {
            message(pfe::tr(L"New mod project"), format(pfe::tr(L"Could not make the project.\n\n%ls"), trText(error).c_str()), true);
            return;
        }
        closeNewProjectPage();
        adoptProject(std::move(project));
        app().status(format(pfe::tr(L"Made the mod project %ls"), widen(c.name).c_str()));
    }

    void place() {
        const int x1 = colLeft(), x2 = x1 + colWidth(), fx = x1 + kit::px(kLabelW), fh = kit::px(kit::kFieldH);
        const int bw = kit::px(kit::kButtonMinW), bh = kit::px(kit::kButtonH), gap = kit::px(kit::kButtonGap);
        auto row = [&](int i) { return rowTop(i) + (kit::px(kRowH) - fh) / 2; };
        name_.setFrame({fx, row(0), x2, row(0) + fh});
        location_.setFrame({fx, row(1), x2 - bw - gap, row(1) + fh});
        browse_.setFrame({x2 - bw, row(1) + (fh - bh) / 2, x2, row(1) + (fh - bh) / 2 + bh});
        id_.setFrame({fx, row(2), x2, row(2) + fh});
        author_.setFrame({fx, row(3), x2, row(3) + fh});
        // The three starts, one under the other.
        for (int i = 0; i < 3; ++i) {
            kit::RadioButton* r = i == 0 ? &empty_ : i == 1 ? &project_ : &package_;
            const int y = rowTop(4) + i * kit::px(26) + kit::px(6);
            r->setFrame({fx, y, x2, y + kit::px(24)});
        }
        const int sy = row(6) + kit::px(18);
        source_.setFrame({fx, sy, x2 - bw - gap, sy + fh});
        sourceBrowse_.setFrame({x2 - bw, sy + (fh - bh) / 2, x2, sy + (fh - bh) / 2 + bh});
        const int barTop = height() - kit::px(kBarH), by = barTop + (kit::px(kBarH) - bh) / 2;
        cancel_.setFrame({x2 - bw, by, x2, by + bh});
        create_.setFrame({x2 - 2 * bw - gap, by, x2 - bw - gap, by + bh});
    }

    kit::TextField name_, location_, id_, author_, source_;
    kit::Button browse_, sourceBrowse_, cancel_, create_;
    kit::RadioGroup from_;
    kit::RadioButton empty_, project_, package_;
    mods::NewProjectPlan plan_;
    std::wstring problem_;
};

}  // namespace

std::unique_ptr<draw::View> makeNewProjectPage(int start) { return std::make_unique<NewProjectPage>(start); }

void focusNewProjectPage(draw::View& page) {
    if (auto* p = dynamic_cast<NewProjectPage*>(&page)) p->focusFirst();
}

void showNewProjectPage(int start) {
    if (!app().main) return;
    app().main->showStart(true);
    auto page = makeNewProjectPage(start);
    draw::View* shown = page.get();
    app().main->startPage().setCover(std::move(page));
    focusNewProjectPage(*shown);
    app().main->invalidate();
}

void closeNewProjectPage() {
    if (app().main) app().main->startPage().setCover(nullptr), app().main->startPage().focus();
}

}  // namespace pfapp
