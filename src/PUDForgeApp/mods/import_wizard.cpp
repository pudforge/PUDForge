// File > Import a Project (docs/MOD_PROJECTS.md 3.7; StarDraft's PRJ-95 to PRJ-104): a new mod project from a
// RuneFoundry project (any release) or from a .w2mod, in three steps: Project (the source and the new project's name
// and place), Parts (what comes over; a part the source does not have says None and why), and Summary (what came over
// and what did not). The source is only read (PRJ-99): a .w2proj is upgraded in the copy, never in place.

#include <cstdlib>

#include "check_box.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "mods/path_safety.h"
#include "mods/project_tab.h"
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

constexpr int kW = 640, kH = 400, kLabelW = 120, kRowH = 34, kStepsH = 44;
constexpr int kBack = 10, kNext = 11;

class ImportWizard {
public:
    ImportWizard(const std::string& source, const mods::NewProjectChoice* target) {
        source_.setText(widen(source));
        if (target) {
            name_.setText(widen(target->name));
            location_.setText(widen(utf8Of(target->location)));
            id_.setText(widen(target->id));
            author_.setText(widen(target->author));
            named_ = true;
        } else {
            const char* shot = app().settingsOff ? std::getenv("PUDFORGE_NEW_LOCATION") : nullptr;
            location_.setText(widen(shot ? std::string(shot) : app().text("Mods/ProjectFolder")));
        }
        source_.setTip(pfe::tr(L"A RuneFoundry project (.w2proj) or a mod (.w2mod); it is only read"));
        name_.setTip(pfe::tr(L"The new project's name; its folder and file are named after it"));
        location_.setTip(pfe::tr(L"The folder the new project's folder is made in"));
        id_.setTip(pfe::tr(L"The mod's id. Empty: the source's"));
        for (kit::TextField* f : {&source_, &name_, &location_, &id_, &author_}) f->onChange = [this, f] { changed(f); };
        sourceBrowse_.setText(pfe::tr(L"Browse..."));
        sourceBrowse_.setTip(pfe::tr(L"Choose the project or the mod to import"));
        sourceBrowse_.onClick = [this] { app().later([this] { chooseSource(); }); };
        locationBrowse_.setText(pfe::tr(L"Browse..."));
        locationBrowse_.setTip(pfe::tr(L"Choose the folder the new project's folder is made in"));
        locationBrowse_.onClick = [this] {
            app().later([this] {
                const std::string f = pickFolder(narrow(location_.text()));
                if (!f.empty()) location_.setText(widen(f)), changed(&location_);
            });
        };
        found_.setWrap(true);
        found_.setTone(kit::LabelTone::Dim);
        problem_.setTone(kit::LabelTone::Warn);
        problem_.setWrap(true);
        for (draw::View* v : std::initializer_list<draw::View*>{&source_, &name_, &location_, &id_, &author_, &sourceBrowse_, &locationBrowse_, &found_, &problem_})
            pane_.add(*v, {});
        pane_.place = [this](Pane&) { place(); };
        pane_.draw = [this](draw::Canvas& c) { paint(c); };
        pane_.setFrame({0, 0, kit::px(kW), kit::px(kH)});
        scan();
    }

    void run() {
        d_.setContent(pane_);
        d_.setButtons({{pfe::tr(L"Back"), kBack, false, false, true, 0, true},
                       {pfe::tr(L"Next"), kNext, true, false, false, 0, true},
                       {pfe::tr(L"Cancel"), 0, false, true}});
        d_.stepped = [this](int r) { stepped(r); };
        // A snapshot can start at a later step (the headless checks of the wizard).
        if (const char* at = app().settingsOff ? std::getenv("PUDFORGE_IMPORT_STEP") : nullptr)
            for (int i = 0; i < std::atoi(at) && step_ < 2; ++i) stepped(kNext);
        refresh();
        runDialog(d_, pfe::tr(L"Import a Remastered Mod Project"), kit::px(kW), kit::px(kH));
    }

private:
    // ---- the steps

    void stepped(int r) {
        if (r == kBack && step_ == 1) step_ = 0;
        else if (r == kNext && step_ == 0 && problem().empty()) step_ = 1;
        else if (r == kNext && step_ == 1) doImport();
        else if (r == kNext && step_ == 2) return d_.close(1);
        refresh();
    }

    void doImport() {
        mods::NewProjectChoice c = choice();
        mods::ModProject project;
        std::vector<std::string> report;
        std::string error;
        if (!mods::importProject(scan_, c, project, report, error)) {
            message(pfe::tr(L"Import a Project"), format(pfe::tr(L"Could not import %ls.\n\n%ls"), source_.text().c_str(), trText(error).c_str()), true);
            return;
        }
        report_ = report;
        step_ = 2;
        if (!app().settingsOff) app().setText("Mods/ProjectFolder", utf8Of(c.location));
        app().log(format(L"Imported %ls into %ls", source_.text().c_str(), widen(utf8Of(project.projectPath)).c_str()));
        for (const std::string& line : report) app().log(L"  " + trText(line));
        adoptProject(std::move(project));
        app().status(format(pfe::tr(L"Imported %ls as a new mod project"), widen(utf8Of(scan_.source.filename())).c_str()));
    }

    void refresh() {
        const bool first = step_ == 0;
        for (draw::View* v : std::initializer_list<draw::View*>{&source_, &name_, &location_, &id_, &author_, &sourceBrowse_, &locationBrowse_, &found_, &problem_})
            v->setVisible(first);
        for (auto& c : checks_) c->setVisible(step_ == 1);
        const std::wstring p = problem();
        problem_.setText(p);
        d_.setEnabledFor(kBack, step_ == 1);
        d_.setEnabledFor(kNext, step_ != 0 || p.empty());
        d_.setTipFor(kNext, step_ == 0 ? p : std::wstring());
        d_.setTextFor(kNext, step_ == 0 ? pfe::tr(L"Next") : step_ == 1 ? pfe::tr(L"Import") : pfe::tr(L"Done"));
        d_.setTextFor(0, step_ == 2 ? pfe::tr(L"Close") : pfe::tr(L"Cancel"));
        place();
        pane_.invalidate();
    }

    // ---- step 1: the source and the new project

    mods::NewProjectChoice choice() const {
        mods::NewProjectChoice c;
        c.name = narrow(name_.text());
        c.id = narrow(id_.text());
        c.author = narrow(author_.text());
        c.location = pathOf(narrow(location_.text()));
        return c;
    }

    std::wstring problem() const {
        if (source_.text().empty()) return pfe::tr(L"Choose the project or the mod to import");
        if (!scanned_) return trText(scanError_);
        const mods::NewProjectPlan plan = mods::planNewProject(choice());
        if (!plan.problem.empty()) return trText(plan.problem);
        if (location_.text().empty()) return pfe::tr(L"Choose where the new project goes");
        return {};
    }

    void chooseSource() {
        static const std::vector<FileFilter> filters = {{"Projects and mods (*.w2proj, *.w2mod)", "w2proj;w2mod"}, {"All files", "*"}};
        const std::string f = openFileDialog(filters);
        if (!f.empty()) source_.setText(widen(f)), changed(&source_);
    }

    void changed(kit::TextField* f) {
        if (f == &source_) scan();
        refresh();
    }

    void scan() {
        scan_ = mods::ImportScan();
        scanError_.clear();
        scanned_ = !source_.text().empty() && mods::scanImport(pathOf(narrow(source_.text())), scan_, scanError_);
        id_.setPlaceholder(widen(scan_.id));
        if (scanned_ && !named_) {
            name_.setText(widen(scan_.name));
            author_.setText(widen(scan_.author));
        }
        if (scanned_) {
            const std::wstring kind = scan_.kind == mods::ImportKind::Project
                                          ? format(pfe::tr(L"A project, saved by RuneFoundry %ls"),
                                                   scan_.release.empty() ? pfe::tr(L"0.6.2 or earlier") : widen(scan_.release).c_str())
                                          : format(pfe::tr(L"A mod, packed by RuneFoundry %ls"), scan_.release.empty() ? pfe::tr(L"0.6.2 or earlier") : widen(scan_.release).c_str());
            found_.setText(format(L"%ls: %ls %ls, %ls", kind.c_str(), widen(scan_.name).c_str(), widen(scan_.version).c_str(),
                                  scan_.author.empty() ? pfe::tr(L"no author") : widen(scan_.author).c_str()));
        } else {
            found_.setText(L"");
        }
        // The parts, each a check box (a part the source does not have: gray, with why).
        for (auto& c : checks_) pane_.remove(*c);
        checks_.clear();
        for (size_t i = 0; i < scan_.parts.size(); ++i) {
            mods::ImportPart& part = scan_.parts[i];
            auto box = std::make_unique<kit::CheckBox>(trText(part.name), part.available && part.selected, [this, i](bool on) { scan_.parts[i].selected = on; });
            box->setEnabled(part.available);
            box->setTip(part.available ? trText(part.what) : trText(part.why));
            pane_.add(*box, {});
            checks_.push_back(std::move(box));
        }
    }

    // ---- the pane

    void place() {
        const int W = pane_.width(), x = kit::px(kLabelW), fh = kit::px(kit::kFieldH), bw = kit::px(kit::kButtonMinW), gap = kit::px(kit::kButtonGap);
        auto row = [&](int i) { return kit::px(kStepsH) + i * kit::px(kRowH) + (kit::px(kRowH) - fh) / 2; };
        source_.setFrame({x, row(0), W - bw - gap, row(0) + fh});
        sourceBrowse_.setFrame({W - bw, row(0) - 2, W, row(0) - 2 + kit::px(kit::kButtonH)});
        found_.setFrame({x, row(1), W, row(1) + kit::px(36)});
        name_.setFrame({x, row(2) + kit::px(8), W, row(2) + kit::px(8) + fh});
        location_.setFrame({x, row(3) + kit::px(8), W - bw - gap, row(3) + kit::px(8) + fh});
        locationBrowse_.setFrame({W - bw, row(3) + kit::px(6), W, row(3) + kit::px(6) + kit::px(kit::kButtonH)});
        id_.setFrame({x, row(4) + kit::px(8), W, row(4) + kit::px(8) + fh});
        author_.setFrame({x, row(5) + kit::px(8), W, row(5) + kit::px(8) + fh});
        problem_.setFrame({x, row(6) + kit::px(12), W, row(6) + kit::px(48)});
        for (size_t i = 0; i < checks_.size(); ++i) {
            const int y = kit::px(kStepsH) + kit::px(40) + int(i) * kit::px(48);
            checks_[i]->setFrame({0, y, kit::px(220), y + kit::px(24)});
        }
    }

    void paint(draw::Canvas& c) {
        const kit::Theme& t = kit::theme();
        const int W = pane_.width();
        // The steps: their numbers and names, the one in front in the accent (PRJ-96).
        const wchar_t* names[] = {L"Project", L"Parts", L"Summary"};
        int x = 0;
        for (int i = 0; i < 3; ++i) {
            const bool on = i == step_, done = i < step_;
            const std::wstring text = std::to_wstring(i + 1) + L"  " + pfe::tr(names[i]);
            const int w = c.measure(text) + kit::px(24);
            if (on) c.roundBox({x, kit::px(4), x + w, kit::px(32)}, t.sel, draw::kNone, float(kit::px(kit::kRadius)));
            c.text({x, kit::px(4), x + w, kit::px(32)}, text, on ? t.accent : done ? t.text : t.dim, draw::kCenter | draw::kMiddle);
            x += w + kit::px(8);
        }
        c.fill({0, kit::px(kStepsH) - kit::px(6), W, kit::px(kStepsH) - kit::px(5)}, t.border);
        if (step_ == 0) {
            const wchar_t* labels[] = {L"Import", L"", L"Name", L"Location", L"Id", L"Author"};
            for (int i = 0; i < 6; ++i) {
                if (!*labels[i]) continue;
                const int y = kit::px(kStepsH) + i * kit::px(kRowH) + (i >= 2 ? kit::px(8) : 0);
                c.text({0, y, kit::px(kLabelW) - kit::px(8), y + kit::px(kRowH)}, pfe::tr(labels[i]), t.dim, draw::kMiddle);
            }
            return;
        }
        if (step_ == 1) {
            c.text({0, kit::px(kStepsH), W, kit::px(kStepsH) + kit::px(32)},
                   pfe::tr(L"What comes over into the new project. Import is new: if a part does not come over as it should, use Help > Report an Issue."),
                   t.dim, draw::kWrap);
            for (size_t i = 0; i < scan_.parts.size() && i < checks_.size(); ++i) {
                const mods::ImportPart& p = scan_.parts[i];
                const Rect r = checks_[i]->frame();
                const std::wstring what = p.available ? format(pfe::tr(L"Native: %ls"), trText(p.what).c_str()) : format(pfe::tr(L"None: %ls"), trText(p.why).c_str());
                c.text({r.right + kit::px(8), r.top, W, r.bottom}, what, p.available ? t.text : t.dim, draw::kMiddle | draw::kEllipsis);
            }
            return;
        }
        // The summary: each part, and what became of it (PRJ-103).
        int y = kit::px(kStepsH);
        c.text({0, y, W, y + kit::px(26)}, pfe::tr(L"The new project is open in a tab of its own"), t.good, draw::kMiddle);
        y += kit::px(34);
        for (const std::string& line : report_) {
            c.icon({0, y + kit::px(4), kit::px(16), y + kit::px(20)}, int(line.find("came over") != std::string::npos ? UiIcon::Check : UiIcon::Info), t.dim,
                   kit::px(16));
            c.text({kit::px(24), y, W, y + kit::px(24)}, trText(line), t.text, draw::kMiddle | draw::kEllipsis);
            y += kit::px(26);
        }
    }

    kit::Dialog d_;
    Pane pane_;
    kit::TextField source_, name_, location_, id_, author_;
    kit::Button sourceBrowse_, locationBrowse_;
    kit::Label found_, problem_;
    std::vector<std::unique_ptr<kit::CheckBox>> checks_;
    mods::ImportScan scan_;
    std::string scanError_;
    bool scanned_ = false, named_ = false;
    std::vector<std::string> report_;
    int step_ = 0;
};

}  // namespace

void showImportWizard(const std::string& source, const mods::NewProjectChoice* target) {
    // (a snapshot's source: the headless checks of the wizard)
    const char* shot = app().settingsOff && source.empty() ? std::getenv("PUDFORGE_IMPORT_SOURCE") : nullptr;
    ImportWizard w(shot ? std::string(shot) : source, target);
    w.run();
}

}  // namespace pfapp
