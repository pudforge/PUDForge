// The Project workspace (docs/MOD_PROJECTS.md 3.6; StarDraft's Project page, PRJ-21, PRJ-42, PRJ-86): the mod's
// details as a working copy that Apply writes to the .w2proj, its cover picture, where the project is, and Build
// .w2mod with the last build and what refused it.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>

#include "app_commands.h"
#include "button.h"
#include "dialog_kit.h"
#include "dialogs.h"
#include "label.h"
#include "main_window.h"
#include "mods/mod_package.h"
#include "mods/path_safety.h"
#include "mods/project_data.h"
#include "mods/scenario_engine.h"
#include "mods/project_tab.h"
#include "recent_files.h"
#include "sdl_host.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"
#include "work_pill.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;
namespace kit = ui::kit;
using draw::Rect;

bool loadPicture(const fs::path& file, draw::Bitmap& out);  // file_preview.cpp
void paintFitted(draw::Canvas& c, draw::Bitmap& b, Rect box);

namespace {

std::wstring trText(const std::string& english) {
    const std::wstring en = widen(english);
    return pfe::tr(en.c_str());
}

constexpr int kLabelW = 120, kRowH = 32, kDescH = 112, kCoverW = 280, kGap = 32;

class ProjectPage : public WorkspacePage {
public:
    explicit ProjectPage(Document& d) : doc_(d) {
        struct Def {
            kit::TextField* f;
            const wchar_t* label;
            const wchar_t* tip;
        };
        const Def defs[] = {
            {&name_, L"Name", L"The mod's name, as the Mods window shows it"},
            {&version_, L"Version", L"Three numbers, as 1.2.0: a new version replaces the old one"},
            {&author_, L"Author", L"Who made the mod"},
            {&id_, L"Id", L"The mod's id: lower-case letters, digits and dashes. Keep it for each new version."},
            {&website_, L"Website", L"Where players find out more (optional)"},
            {&description_, L"Description", L"What the mod changes, for players"},
        };
        for (const Def& def : defs) {
            def.f->setTip(pfe::tr(def.tip));
            def.f->onChange = [this] { changed(); };
            add(*def.f, {});
            labels_.push_back(def.label);
        }
        description_.setMultiline(true);
        description_.setWrap(true);
        problems_.setWrap(true);
        problems_.setTone(kit::LabelTone::Warn);
        add(problems_, {});

        coverPick_.setText(pfe::tr(L"Select\x2026"));
        coverPick_.setTip(pfe::tr(L"Select the picture the Mods window shows for the mod (PNG)"));
        coverPick_.onClick = [this] { app().later([this] { chooseCover(); }); };
        coverRemove_.setText(pfe::tr(L"Remove"));
        coverRemove_.setTip(pfe::tr(L"Build the mod with no picture"));
        coverRemove_.onClick = [this] {
            work_.previewImage.clear();
            loadCover();
            changed();
        };
        add(coverPick_, {});
        add(coverRemove_, {});

        folder_.setPath(true);
        folder_.setTone(kit::LabelTone::Dim);
        add(folder_, {});
        showFolder_.setText(pfe::tr(L"Show folder"));
        showFolder_.setTip(commandTip("project.folder"));
        showFolder_.onClick = [] { app().later([] { app().run("project.folder"); }); };
        add(showFolder_, {});

        build_.setText(pfe::tr(L"Build .w2mod\x2026"));
        build_.setTone(kit::Tone::Primary);
        build_.setTip(commandTip("project.build"));
        build_.onClick = [] { app().later([] { app().run("project.build"); }); };
        add(build_, {});
        lastBuild_.setPath(true);
        add(lastBuild_, {});
        buildProblems_.setWrap(true);
        buildProblems_.setTone(kit::LabelTone::Bad);
        add(buildProblems_, {});
        revert();
    }

    // (against what the fields showed, not the file: a field can show a value a little differently, as a description
    // with a control character in it)
    bool edited() const override {
        for (int i = 0; i < 6; ++i)
            if (field(i).text() != shown_[i]) return true;
        return work_.previewImage != project().previewImage;
    }

    void apply() override {
        mods::ModProject& p = project();
        const mods::ProjectDetails before = mods::detailsOf(p);
        mods::setDetails(p, current());
        std::string error;
        if (!p.save(error)) {
            mods::setDetails(p, before);
            message(pfe::tr(L"Apply"), format(pfe::tr(L"Could not write %ls.\n\n%ls"), widen(utf8Of(p.projectPath)).c_str(), trText(error).c_str()), true);
            return;
        }
        app().status(format(pfe::tr(L"Wrote the details of %ls"), widen(p.name).c_str()));
        revert();  // (the fields as written)
        projectRenamed(doc_);
    }

    void revert() override {
        work_ = mods::detailsOf(project());
        name_.setText(widen(work_.name));
        version_.setText(widen(work_.version));
        author_.setText(widen(work_.author));
        id_.setText(widen(work_.id));
        website_.setText(widen(work_.website));
        description_.setText(widen(work_.description));
        for (int i = 0; i < 6; ++i) shown_[i] = field(i).text();
        loadCover();
        refresh();
    }

    std::wstring applyTip() const override { return pfe::tr(L"Write the details to the project file"); }
    void focusFirst() override { name_.focus(); }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        refreshBuild();
        for (size_t i = 0; i < labels_.size(); ++i) {
            const Rect r = rowRect(int(i));
            c.text({r.left - kit::px(kLabelW), r.top, r.left - kit::px(8), r.top + kit::px(kRowH)}, pfe::tr(labels_[i]), t.dim,
                   draw::kMiddle | draw::kEllipsis);
        }
        // The headings.
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true}));
        c.text({coverX_, 0, width(), kit::px(kRowH)}, pfe::tr(L"Cover"), t.text, draw::kMiddle);
        c.text({0, buildY_, leftW_, buildY_ + kit::px(kRowH)}, pfe::tr(L"Folder and build"), t.text, draw::kMiddle);
        c.setFont(was);
        c.fill({0, buildY_ + kit::px(kRowH) - 1, leftW_, buildY_ + kit::px(kRowH)}, t.border);
        // The cover: the picture, or a frame that says there is none.
        const Rect box = coverBox();
        c.roundBox(box, t.panel, t.border, float(kit::px(kit::kRadius)));
        if (cover_.width() > 0) paintFitted(c, cover_, {box.left + kit::px(4), box.top + kit::px(4), box.right - kit::px(4), box.bottom - kit::px(4)});
        else c.text(box, work_.previewImage.empty() ? pfe::tr(L"None") : pfe::tr(L"The picture could not be read"), t.dim, draw::kCenter | draw::kMiddle);
        const int folderY = buildY_ + kit::px(kRowH + 8);
        c.text({0, folderY, kit::px(kLabelW) - kit::px(8), folderY + kit::px(kRowH)}, pfe::tr(L"Project"), t.dim, draw::kMiddle);
        c.text({0, folderY + kit::px(kRowH), kit::px(kLabelW) - kit::px(8), folderY + 2 * kit::px(kRowH)}, pfe::tr(L"Last build"), t.dim, draw::kMiddle);
    }

    void resized() override { place(); }

private:
    mods::ModProject& project() const { return doc_.project->project; }

    const kit::TextField& field(int i) const {
        const kit::TextField* fields[] = {&name_, &version_, &author_, &id_, &website_, &description_};
        return *fields[i];
    }

    // The project's details with the fields the user changed.
    mods::ProjectDetails current() const {
        mods::ProjectDetails d = mods::detailsOf(project());
        std::string* values[] = {&d.name, &d.version, &d.author, &d.id, &d.website, &d.description};
        for (int i = 0; i < 6; ++i)
            if (field(i).text() != shown_[i]) *values[i] = narrow(field(i).text());
        d.previewImage = work_.previewImage;
        return d;
    }

    void changed() {
        refresh();
        if (app().main) app().main->invalidate();  // (the bar, the rail's dot, the tab's)
    }

    // The problems a build would refuse, under the fields.
    void refresh() {
        std::wstring text;
        for (const std::string& p : mods::detailsProblems(current())) text += (text.empty() ? L"" : L"\n") + trText(p);
        problems_.setText(text);
        coverRemove_.setEnabled(!work_.previewImage.empty());
        place();
        invalidate();
    }

    void refreshBuild() {
        const ProjectTab& t = *doc_.project;
        const std::wstring last = t.building ? pfe::tr(L"Building") : t.lastBuild.empty() ? pfe::tr(L"None") : widen(t.lastBuild);
        if (lastBuild_.text() != last) lastBuild_.setText(last);
        std::wstring problems;
        for (const std::string& p : t.lastProblems) problems += (problems.empty() ? L"" : L"\n") + trText(p);
        if (buildProblems_.text() != problems) buildProblems_.setText(problems), place();
        if (build_.enabled() == t.building) build_.setEnabled(!t.building);
        if (const std::wstring f = widen(utf8Of(project().projectPath)); folder_.text() != f) folder_.setText(f);
    }

    void loadCover() {
        cover_.resize(0, 0);
        if (work_.previewImage.empty()) return;
        loadPicture((project().projectDirectory() / pathOf(work_.previewImage)).lexically_normal(), cover_);
    }

    void chooseCover() {
        static const std::vector<FileFilter> filters = {{"PNG pictures (*.png)", "png;PNG"}, {"All files", "*"}};
        const std::string file = openFileDialog(filters, utf8Of(project().projectDirectory()));
        if (file.empty()) return;
        std::string relative, error;
        if (!mods::adoptCover(project(), pathOf(file), relative, error)) {
            message(pfe::tr(L"Cover"), format(pfe::tr(L"Could not use %ls.\n\n%ls"), widen(file).c_str(), trText(error).c_str()), true);
            return;
        }
        work_.previewImage = relative;
        loadCover();
        changed();
    }

    Rect rowRect(int i) const {
        const int x = kit::px(kLabelW), fh = kit::px(kit::kFieldH), rh = kit::px(kRowH);
        const int top = i * rh + (rh - fh) / 2;
        if (i == 5) return {x, top, leftW_, top + kit::px(kDescH)};
        return {x, top, leftW_, top + fh};
    }

    Rect coverBox() const {
        const int w = std::max(0, width() - coverX_);
        return {coverX_, kit::px(kRowH + 4), coverX_ + std::min(w, kit::px(kCoverW)), kit::px(kRowH + 4) + std::min(w, kit::px(kCoverW)) * 3 / 4};
    }

    void place() {
        const int W = width();
        const int coverW = kit::px(kCoverW);
        leftW_ = std::max(kit::px(320), std::min(kit::px(640), W - coverW - kit::px(kGap)));
        coverX_ = leftW_ + kit::px(kGap);
        kit::TextField* fields[] = {&name_, &version_, &author_, &id_, &website_, &description_};
        for (int i = 0; i < 6; ++i) fields[i]->setFrame(rowRect(i));
        int y = rowRect(5).bottom + kit::px(8);
        const int probH = problems_.text().empty() ? 0 : kit::px(18) * (1 + int(std::count(problems_.text().begin(), problems_.text().end(), L'\n')));
        problems_.setFrame({kit::px(kLabelW), y, leftW_, y + probH});
        y += probH + kit::px(16);
        buildY_ = y;
        const Rect box = coverBox();
        const int bh = kit::px(kit::kButtonH), bw = kit::px(kit::kButtonMinW);
        coverPick_.setFrame({box.left, box.bottom + kit::px(8), box.left + bw, box.bottom + kit::px(8) + bh});
        coverRemove_.setFrame({box.left + bw + kit::px(kit::kButtonGap), box.bottom + kit::px(8), box.left + 2 * bw + kit::px(kit::kButtonGap),
                               box.bottom + kit::px(8) + bh});
        const int rh = kit::px(kRowH), x = kit::px(kLabelW);
        int ry = buildY_ + rh + kit::px(8);
        const int showW = kit::px(120);
        folder_.setFrame({x, ry, leftW_ - showW - kit::px(8), ry + rh});
        showFolder_.setFrame({leftW_ - showW, ry + (rh - bh) / 2, leftW_, ry + (rh - bh) / 2 + bh});
        ry += rh;
        lastBuild_.setFrame({x, ry, leftW_, ry + rh});
        ry += rh;
        const int bpH = buildProblems_.text().empty() ? 0 : kit::px(18) * (1 + int(std::count(buildProblems_.text().begin(), buildProblems_.text().end(), L'\n')));
        buildProblems_.setFrame({x, ry, leftW_, ry + bpH});
        ry += bpH + kit::px(8);
        const int buildW = kit::px(150);
        build_.setFrame({x, ry, x + buildW, ry + bh});
    }

    Document& doc_;
    mods::ProjectDetails work_;  // the cover as chosen (the fields hold the rest)
    std::vector<const wchar_t*> labels_;
    std::wstring shown_[6];  // what the fields showed after the last revert
    kit::TextField name_, version_, author_, id_, website_, description_;
    kit::Label problems_, folder_, lastBuild_, buildProblems_;
    kit::Button coverPick_, coverRemove_, showFolder_, build_;
    draw::Bitmap cover_;
    int leftW_ = 0, coverX_ = 0, buildY_ = 0;
};

// ------------------------------------------------------------------ build

struct BuildJob {
    std::mutex lock;
    bool finished = false, ok = false;
    std::string error, step;
    mods::ModManifest built;
    int pill = 0;
    std::function<void()> finish;
};

// Each 250 ms: the step in the pill, until the thread is done.
void pollBuild(std::shared_ptr<BuildJob> job) {
    bool done = false;
    std::string step;
    {
        std::lock_guard<std::mutex> hold(job->lock);
        done = job->finished, step = job->step;
    }
    if (done) {
        endWork(job->pill);
        const auto finish = std::move(job->finish);  // (the job and its finish hold each other until now)
        finish();
        return;
    }
    if (!step.empty()) workProgress(job->pill, 0, 0, widen(step));
    if (app().host) app().host->timer(250, [job] { pollBuild(job); });
}

}  // namespace

std::unique_ptr<WorkspacePage> makeProjectPage(Document& d) { return std::make_unique<ProjectPage>(d); }

void buildProject(Document& d) { buildProjectTo(d, {}, {}); }

void buildProjectTo(Document& d, std::string dest, std::function<void(const std::string&)> then) {
    if (!d.project || d.project->building) return;
    App& a = app();
    // Step 1: the details as they show (PRJ-28: the steps in order, the first that fails is named).
    if (projectDirty(d)) {
        const int r = ask(pfe::tr(L"Build"), pfe::tr(L"The details have changes that are not applied. Apply them before the build?"),
                          {{pfe::tr(L"&Apply and build"), 1, true}, {pfe::tr(L"Cancel"), 0, false, true}});
        if (r != 1) return;
        d.project->projectPage->apply();
        if (projectDirty(d)) return;
    }
    ProjectTab& t = *d.project;
    const mods::ModProject& p = t.project;
    // Step 2: the details a mod must have.
    t.lastProblems = mods::detailsProblems(mods::detailsOf(p));
    if (!t.lastProblems.empty()) {
        for (const std::string& line : t.lastProblems) a.log(format(L"Build of %ls: %ls", widen(p.name).c_str(), trText(line).c_str()), 2);
        a.status(format(pfe::tr(L"Did not build %ls: the details have %ls (Project workspace)"), widen(p.name).c_str(),
                        plural(int(t.lastProblems.size()), L"problem", L"problems").c_str()),
                 2);
        if (a.main) a.main->invalidate();
        return;
    }
    // Step 3: the rules against their maps (RuneFoundry's ProblemsInRules): a rule that can never be met, or that the
    // map ends at once, refuses the build rather than ship a mission that cannot be won.
    t.lastProblems = mods::rulesProblems(p.scenarios, [&p](const std::string& path) {
        std::string bytes;
        mods::GameFiles files{mods::gameDataFolder(remasteredRoot()), modVault()};
        if (remasteredRoot().empty()) files.gameData.clear();
        mods::readProjectOrStock(p, files, path, bytes);
        return std::vector<uint8_t>(bytes.begin(), bytes.end());
    });
    if (!t.lastProblems.empty()) {
        for (const std::string& line : t.lastProblems) a.log(format(L"Build of %ls: %ls", widen(p.name).c_str(), trText(line).c_str()), 2);
        a.status(format(pfe::tr(L"Did not build %ls: the scenario rules have %ls (Campaign workspace)"), widen(p.name).c_str(),
                        plural(int(t.lastProblems.size()), L"problem", L"problems").c_str()),
                 2);
        if (a.main) a.main->invalidate();
        return;
    }
    // Where to: the last folder, the mod's id as the name.
    const std::string name = (p.id.empty() ? mods::suggestModId(p.name) : p.id) + ".w2mod";
    // (a snapshot opens no file dialog: PUDFORGE_BUILD_TO names the file, else it does not build)
    if (dest.empty()) {
        const char* shot = a.settingsOff ? std::getenv("PUDFORGE_BUILD_TO") : nullptr;
        if (a.settingsOff && !shot) return;
        dest = shot ? std::string(shot) : saveFileDialog(name, {{"Warcraft II mods (*.w2mod)", "w2mod"}});
        if (dest.empty()) return;
    }
    if (!mods::isModPackageFile(pathOf(dest))) dest += ".w2mod";
    // Steps 3 and 4: hash and write, on a thread, from a copy of the project (the tab can close meanwhile).
    auto job = std::make_shared<BuildJob>();
    std::weak_ptr<ProjectTab> tab = d.project;
    const mods::ModProject copy = p;
    const fs::path root = remasteredRoot();
    const mods::Vault* vault = modVault();
    t.building = true;
    a.status(format(pfe::tr(L"Building %ls"), widen(pfe::fileNameOf(dest)).c_str()));
    auto work = [job, copy, root, vault, dest] {
        std::string error;
        mods::ModManifest built;
        const bool ok = mods::buildModPackage(copy, pathOf(dest), root.empty() ? nullptr : &root, vault, built, error, [job](const std::string& step) {
            std::lock_guard<std::mutex> hold(job->lock);
            job->step = step;
        });
        std::lock_guard<std::mutex> hold(job->lock);
        job->ok = ok, job->error = error, job->built = std::move(built), job->finished = true;
    };
    auto finish = [job, tab, dest, then] {
        App& a = app();
        std::shared_ptr<ProjectTab> t = tab.lock();
        if (t) {
            t->building = false;
            t->lastProblems.clear();
            if (job->ok) t->lastBuild = dest;
            else t->lastProblems.push_back(job->error);
        }
        if (job->ok) {
            a.status(format(pfe::tr(L"Built %ls: %ls"), widen(pfe::fileNameOf(dest)).c_str(),
                            plural(int(job->built.files.size()), L"file", L"files").c_str()));
            a.log(format(L"Built %ls", widen(dest).c_str()));
        } else {
            a.log(format(L"Build of %ls: %ls", widen(dest).c_str(), widen(job->error).c_str()), 2);
            a.status(format(pfe::tr(L"Did not build %ls: %ls"), widen(pfe::fileNameOf(dest)).c_str(), trText(job->error).c_str()), 2);
        }
        if (a.main) a.main->invalidate(), a.main->menusChanged();
        if (job->ok && then) then(dest);
    };
    // A snapshot has no event loop to hear back on: it builds before the picture.
    if (a.settingsOff || !a.host) {
        work();
        return finish();
    }
    job->pill = beginWork(format(pfe::tr(L"Building %ls"), widen(pfe::fileNameOf(dest)).c_str()));
    job->finish = finish;
    std::thread(work).detach();
    a.host->timer(250, [job] { pollBuild(job); });
    if (a.main) a.main->menusChanged();
}

}  // namespace pfapp
