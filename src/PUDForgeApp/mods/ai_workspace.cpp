// The AI Scripts workspace of a mod project (docs/MOD_PROJECTS.md 3.6; RuneFoundry's AI tab; StarDraft's AIS-*): the
// project's Rez/ai.bin, its 84 slots down the left with the room each has, the chosen script as rows (an action, what
// it is about and a value; ai_blocks.h) or as text, Add Wave, Copy and Replace through the clipboard, the game's own
// script back, and Make room.
//
// A working copy, as the Units workspace's: Apply writes the file as one step of the project's history, Revert drops
// what was not applied. A script that outgrows its slot cannot be written in place; Make room lays the file out again
// (every script moves, so RuneFoundry's warning stays), after checking that the new layout says what the old one did.

#include <SDL3/SDL_clipboard.h>

#include <algorithm>
#include <cstring>

#include "dialogs.h"
#include "dropdown.h"
#include "icon_button.h"
#include "label.h"
#include "main_window.h"
#include "list_view.h"
#include "map_window_pages.h"
#include "mods/ai_blocks.h"
#include "mods/mod_workspaces.h"
#include "text.h"
#include "text_field.h"
#include "theme.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;
namespace kit = ui::kit;

namespace {

constexpr int kHeader = 4;      // the two words every script opens with
constexpr int kRoomWarning = 6;  // "almost no room left" (RuneFoundry's AiRoomWarning)

struct AiBinFree {
    void operator()(pf_ai_bin* b) const { pf_ai_bin_free(b); }
};
using AiBin = std::unique_ptr<pf_ai_bin, AiBinFree>;

AiBin openBin(const std::string& bytes) {
    if (bytes.empty()) return nullptr;
    pf_status st = PF_OK;
    return AiBin(pf_ai_bin_open_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st));
}

std::string coreText(int (*fn)(int, char*, int), int value) {
    char buf[256] = {};
    return fn(value, buf, int(sizeof buf)) > 0 ? std::string(buf) : std::string();
}

std::string ticksText(uint32_t ticks) {
    char buf[64] = {};
    return pf_ai_describe_ticks(ticks, buf, int(sizeof buf)) > 0 ? std::string(buf) : std::to_string(ticks);
}

// The same instructions, a goto's byte aside (a layout moves them).
bool sameScript(const pf_ai_bin* a, const pf_ai_bin* b, int s) {
    const int n = pf_ai_bin_instruction_count(a, s);
    if (n != pf_ai_bin_instruction_count(b, s)) return false;
    for (int i = 0; i < n; ++i) {
        pf_ai_instruction x{}, y{};
        pf_ai_bin_instruction(a, s, i, &x);
        pf_ai_bin_instruction(b, s, i, &y);
        if (x.opcode != y.opcode || x.unknown != y.unknown || x.length != y.length) return false;
        if (!(x.unknown == 0 && x.opcode == PF_AI_OP_GOTO) && (x.target != y.target || x.value != y.value)) return false;
    }
    return true;
}

class AiWorkspace : public WorkspacePage {
public:
    explicit AiWorkspace(Document& d) : doc_(d) {
        slots_.setRowHeight(28);
        slots_.setCount(PF_AI_SLOTS);
        slots_.label = [](int s) { return slotName(s); };
        slots_.paintRow = [this](draw::Canvas& c, int s, draw::Rect r, kit::RowState st) { paintSlot(c, s, r, st); };
        slots_.onSelect = [this] {
            const int s = slots_.cursor();
            if (s >= 0 && s != script_) showScript(s);
        };
        add(slots_, {});

        workspaceButton(*this, blocks_, int(UiIcon::ListView), L"Show the script as rows", [this] { setText(false); });
        workspaceButton(*this, textMode_, int(UiIcon::Code), L"Show the script as text", [this] { setText(true); });
        workspaceButton(*this, addRow_, int(UiIcon::Add), L"Add a row below the chosen one", [this] { addRow(); });
        workspaceButton(*this, removeRow_, int(UiIcon::Remove), L"Remove the chosen row", [this] { removeRow(); });
        workspaceButton(*this, wave_, int(UiIcon::Attack), L"Add an attack wave above the chosen row", [this] { addWave(); });
        workspaceButton(*this, copy_, int(UiIcon::Copy), L"Copy the script to the clipboard as text", [this] { copyScript(); });
        workspaceButton(*this, paste_, int(UiIcon::Paste), L"Replace the script with the text on the clipboard", [this] { replaceFromClipboard(); });
        workspaceButton(*this, gameScript_, int(UiIcon::Undo), L"Put the game's own script back in this slot", [this] { gameScript(); });
        workspaceButton(*this, makeRoom_, int(UiIcon::ResizeMap), L"Lay the file out again so scripts can grow", [this] { makeRoom(); });
        room_.setTone(kit::LabelTone::Dim);
        add(room_, {});

        rows_.setColumns({{pfe::tr(L"Byte"), 60, kit::ColAlign::Right}, {pfe::tr(L"Action"), 150}, {pfe::tr(L"What it does"), 420}});
        rows_.cell = [this](int i, size_t k) { return rowCell(i, k); };
        rows_.onSelect = [this] { inspect(); };
        rows_.setEmptyHint(pfe::tr(L"None"));
        add(rows_, {});

        std::vector<kit::DropdownItem> actions;
        for (int a = 0; a < PF_AI_OTHER; ++a) actions.push_back({trEnglish(pf_ai_action_label(a) ? pf_ai_action_label(a) : "?")});
        action_.setItems(actions);
        action_.setTip(pfe::tr(L"What the row does"));
        action_.onChange = [this](int a) { editRow([a](mods::AiBlock& b) { b.setAction(a); }); };
        subject_.setTip(pfe::tr(L"What the row is about"));
        subject_.onChange = [this](int k) {
            if (k < 0 || k >= int(subjects_.size())) return;
            const int t = subjects_[size_t(k)];
            editRow([t](mods::AiBlock& b) { b.target = t; });
        };
        value_.setTip(pfe::tr(L"The row's number"));
        value_.onValue = [this](int64_t v) { editRow([v](mods::AiBlock& b) { b.value = v; }); };
        aim_.setTip(pfe::tr(L"Where the goto jumps to"));
        aim_.onChange = [this](int k) {
            if (k < 0 || k >= int(aimChoices_.size())) return;
            const int to = aimChoices_[size_t(k)].offset;
            editRow([to](mods::AiBlock& b) { b.value = to; });
        };
        reading_.setWrap(true);
        reading_.setTone(kit::LabelTone::Dim);
        for (draw::View* v : std::initializer_list<draw::View*>{&action_, &subject_, &value_, &aim_, &reading_}) add(*v, {});

        text_.setMultiline(true);
        text_.setWrap(false);
        text_.setFont({draw::Face::Mono});
        text_.onChange = [this] { checkText(); };
        add(text_, {});
        textCheck_.setWrap(true);
        add(textCheck_, {});
        useText_.setText(pfe::tr(L"Use the Text"));
        useText_.setTip(pfe::tr(L"Replace the script with the text above"));
        useText_.onClick = [this] { app().later([this] { useText(); }); };
        add(useText_, {});

        none_.setWrap(true);
        none_.setTone(kit::LabelTone::Dim);
        add(none_, {});
        load();
    }

    bool edited() const override { return bin_ && edited_; }
    std::wstring applyTip() const override { return pfe::tr(L"Write the changes to Rez/ai.bin in the project"); }
    void focusFirst() override { slots_.focus(); }

    void apply() override {
        if (!edited()) return;
        size_t n = 0;
        pf_status st = PF_OK;
        uint8_t* out = pf_ai_bin_write(bin_.get(), &n, &st);
        if (!out) {
            const char* why = pf_ai_bin_last_error(bin_.get());
            app().status(format(pfe::tr(L"Could not write Rez/ai.bin: %ls; Make Room lets the scripts grow"), trEnglish(why ? why : "").c_str()), 2);
            return;
        }
        const std::string bytes(reinterpret_cast<const char*>(out), n);
        pf_buffer_free(out);
        ProjectTab& t = *doc_.project;
        const mods::GameFiles game = projectGameFiles();
        bool kept = true;
        const bool ok = projectChange(doc_, "Edit AI Scripts", {mods::kAiBinPath}, [&](std::string& error) {
            return mods::writeOrDropOverride(t.project, game, mods::kAiBinPath, bytes, kept, error);
        }, {});
        if (!ok) return;
        app().status(kept ? pfe::tr(L"Wrote Rez/ai.bin") : pfe::tr(L"Wrote Rez/ai.bin, which is the game's again, so the project leaves it out"));
        load();
    }

    void revert() override { load(); }

    void resized() override {
        const int W = width(), H = height(), g = kit::px(12), fh = kit::px(kit::kFieldH), ib = kit::px(kit::IconButton::preferredSize());
        const int lw = kit::px(240);
        slots_.setFrame({0, 0, lw, H});
        int x = lw + g;
        for (kit::IconButton* b : {&blocks_, &textMode_, &addRow_, &removeRow_, &wave_, &copy_, &paste_, &gameScript_, &makeRoom_}) {
            b->setFrame({x, 0, x + ib, ib});
            x += ib + kit::px(4);
            if (b == &textMode_ || b == &wave_ || b == &paste_) x += kit::px(10);
        }
        room_.setFrame({x + kit::px(8), 0, W, ib});
        const int top = ib + kit::px(10), inspectH = kit::px(118);
        rows_.setFrame({lw + g, top, W, H - inspectH - kit::px(8)});
        const int iy = H - inspectH, ix = lw + g;
        action_.setFrame({ix, iy, ix + kit::px(200), iy + fh});
        subject_.setFrame({ix + kit::px(208), iy, ix + kit::px(470), iy + fh});
        value_.setFrame({ix + kit::px(478), iy, ix + kit::px(600), iy + fh});
        aim_.setFrame({ix + kit::px(208), iy, ix + kit::px(470), iy + fh});
        reading_.setFrame({ix, iy + fh + kit::px(8), W, H});
        text_.setFrame({lw + g, top, W, H - kit::px(70)});
        textCheck_.setFrame({lw + g, H - kit::px(62), W - kit::px(150), H});
        useText_.setFrame({W - kit::px(140), H - kit::px(62), W, H - kit::px(62) + kit::px(kit::kButtonH)});
        none_.setFrame({0, 0, W, kit::px(80)});
        visibility();
    }

    void paint(draw::Canvas&) override {
        if (doc_.project->revision != seen_ && !edited() && !reloading_) {
            reloading_ = true;
            app().later([this] {
                reloading_ = false;
                load();
            });
        }
        const bool have = bin_ != nullptr, rowsOk = have && !text_mode_ && editable();
        const int at = rows_.cursor();
        const bool row = rowsOk && at >= 0 && at < int(blocks.size());
        enableButton(addRow_, rowsOk);
        enableButton(removeRow_, row);
        enableButton(wave_, rowsOk);
        enableButton(copy_, have);
        enableButton(paste_, have && editable());
        enableButton(gameScript_, have && stock_ && changedVsGame(script_));
        enableButton(makeRoom_, have);
        blocks_.setOn(!text_mode_);
        textMode_.setOn(text_mode_);
    }

private:
    // --------------------------------------------------------------- reading

    void load() {
        seen_ = doc_.project->revision;
        const mods::GameFiles game = projectGameFiles();
        std::string bytes, stock;
        mods::readProjectOrStock(doc_.project->project, game, mods::kAiBinPath, bytes);
        game.readStock(mods::kAiBinPath, stock);
        bin_ = openBin(bytes);
        stock_ = openBin(stock);
        edited_ = false;
        if (!bin_)
            none_.setText(pfe::tr(L"Rez/ai.bin cannot be read. Select Warcraft II Remastered (Tools > Warcraft II Data): the project starts from its files."));
        showScript(std::clamp(script_, 0, PF_AI_SLOTS - 1));
        visibility();
    }

    void visibility() {
        const bool have = bin_ != nullptr;
        for (draw::View* v : std::initializer_list<draw::View*>{&slots_, &room_, &blocks_, &textMode_, &addRow_, &removeRow_, &wave_, &copy_, &paste_,
                                                               &gameScript_, &makeRoom_})
            v->setVisible(have);
        for (draw::View* v : std::initializer_list<draw::View*>{&rows_, &action_, &subject_, &value_, &aim_, &reading_}) v->setVisible(have && !text_mode_);
        for (draw::View* v : std::initializer_list<draw::View*>{&text_, &textCheck_, &useText_}) v->setVisible(have && text_mode_);
        none_.setVisible(!have);
        inspectVisibility();
    }

    static std::wstring slotName(int s) {
        const char* n = pf_ai_slot_name(s);
        if (!n || !*n) n = pf_ai_name(s);
        return format(L"%2d  %ls", s, n ? trEnglish(n).c_str() : L"");
    }

    bool editable() const {
        return bin_ && pf_ai_bin_has_script(bin_.get(), script_) && !pf_ai_bin_script_empty(bin_.get(), script_) &&
               !pf_ai_bin_script_is_stub(bin_.get(), script_);
    }

    bool changedVsGame(int s) const {
        if (!bin_ || !stock_ || !pf_ai_bin_has_script(bin_.get(), s)) return false;
        return !sameScript(bin_.get(), stock_.get(), s);
    }

    int room(int s) const { return pf_ai_bin_script_capacity(bin_.get(), s) - pf_ai_bin_script_code_length(bin_.get(), s); }

    void showScript(int s) {
        script_ = s;
        if (slots_.cursor() != s || !slots_.isSelected(s)) slots_.selectOnly(s);
        slots_.ensureVisible(s);
        rereadRows(0);
        if (text_mode_) fillText();
    }

    void rereadRows(int keep) {
        blocks = bin_ ? mods::readScriptBlocks(bin_.get(), script_) : std::vector<mods::AiBlock>();
        aims_ = mods::scriptJumpTargets(blocks);
        rows_.setCount(int(blocks.size()));
        if (!blocks.empty()) {
            const int at = std::clamp(keep, 0, int(blocks.size()) - 1);
            rows_.selectOnly(at);
            rows_.ensureVisible(at);
        } else {
            rows_.clearSelection();
        }
        roomText();
        inspect();
        slots_.invalidate();
        rows_.invalidate();
    }

    void roomText() {
        if (!bin_) return;
        std::wstring s;
        if (!pf_ai_bin_has_script(bin_.get(), script_) || pf_ai_bin_script_empty(bin_.get(), script_)) {
            s = pfe::tr(L"An empty slot: no mission runs it");
        } else if (pf_ai_bin_script_is_stub(bin_.get(), script_)) {
            s = format(pfe::tr(L"Runs the code at byte %d of another script: Make Room gives it a copy of its own"), pf_ai_bin_script_jumps_away_to(bin_.get(), script_));
        } else {
            const int cap = pf_ai_bin_script_capacity(bin_.get(), script_), used = pf_ai_bin_script_code_length(bin_.get(), script_);
            s = format(pfe::tr(L"%d of %d bytes, %d left"), used, cap, cap - used);
            int shared[8] = {};
            const int n = pf_ai_bin_script_shared_with(bin_.get(), script_, shared, 8);
            if (n > 0) s += format(pfe::tr(L"; shares its bytes with slot %d"), shared[0]);
        }
        room_.setText(s);
    }

    std::wstring rowCell(int i, size_t k) const {
        if (i < 0 || i >= int(blocks.size())) return {};
        const mods::AiBlock& b = blocks[size_t(i)];
        switch (k) {
        case 0: return std::to_wstring(b.offset);
        case 1: return b.decoded() ? trEnglish(pf_ai_action_label(b.action()) ? pf_ai_action_label(b.action()) : "") : std::wstring(pfe::tr(L"Not decoded"));
        default: {
            if (b.ins.opcode == PF_AI_OP_GOTO && b.decoded()) {
                for (const mods::AiJumpTarget& t : aims_)
                    if (t.offset == int(b.ins.value)) return format(pfe::tr(L"Go to %ls"), trEnglish(t.label).c_str());
            }
            return trEnglish(mods::aiRowString(&pf_ai_bin_describe_instruction, bin_.get(), script_, i));
        }
        }
    }

    // --------------------------------------------------------------- the chosen row

    void inspect() {
        const int at = rows_.cursor();
        const mods::AiBlock* b = at >= 0 && at < int(blocks.size()) ? &blocks[size_t(at)] : nullptr;
        inspecting_ = b;
        if (b) {
            action_.setValue(b->decoded() ? b->action() : -1);
            subjects_.clear();
            std::vector<kit::DropdownItem> items;
            uint8_t subj[256] = {};
            const int n = b->decoded() ? std::min(256, pf_ai_action_subjects(b->action(), subj, 256)) : 0;
            const bool wait = b->ins.opcode == PF_AI_OP_WAIT;
            int chosen = -1;
            for (int k = 0; k < n; ++k) {
                subjects_.push_back(subj[k]);
                const std::string name = wait ? coreText(&pf_ai_wait_short, subj[k]) : coreText(&pf_ai_variable_name, subj[k]);
                items.push_back({name.empty() ? format(L"$%02X", subj[k]) : trEnglish(name)});
                if (int(b->ins.target) == subj[k]) chosen = k;
            }
            subject_.setItems(items);
            subject_.setValue(chosen);
            const bool sleep = b->ins.opcode == PF_AI_OP_SLEEP;
            value_.setValue(int64_t(b->ins.value));
            aimChoices_ = mods::gotoChoices(b->ins.value, aims_);
            std::vector<kit::DropdownItem> aimItems;
            int aimAt = -1;
            for (size_t k = 0; k < aimChoices_.size(); ++k) {
                aimItems.push_back({trEnglish(aimChoices_[k].label)});
                if (aimChoices_[k].offset == int(b->ins.value)) aimAt = int(k);
            }
            aim_.setItems(aimItems);
            aim_.setValue(aimAt);
            std::string reading = mods::aiRowString(&pf_ai_bin_advice, bin_.get(), script_, at);
            if (reading.empty()) reading = mods::aiRowString(&pf_ai_bin_caution, bin_.get(), script_, at);
            if (reading.empty() && sleep) reading = ticksText(b->ins.value);
            if (!b->decoded()) reading = "PUDForge does not decode this instruction: it is kept as it is.";
            reading_.setText(trEnglish(reading));
        }
        inspectVisibility();
        invalidate();
    }

    void inspectVisibility() {
        const bool show = bin_ && !text_mode_ && inspecting_ != nullptr;
        const mods::AiBlock* b = show ? inspecting_ : nullptr;
        const bool decoded = b && b->decoded() && editable();
        const bool isGoto = decoded && b->ins.opcode == PF_AI_OP_GOTO;
        const bool hasSubject = decoded && !isGoto && b->ins.opcode != PF_AI_OP_SLEEP && !subjects_.empty();
        const bool hasValue = decoded && !isGoto && b->ins.opcode != PF_AI_OP_WAIT;
        action_.setVisible(show);
        action_.setEnabled(decoded);
        subject_.setVisible(hasSubject);
        aim_.setVisible(isGoto);
        value_.setVisible(hasValue);
        reading_.setVisible(show);
    }

    // A change to the chosen row: the rows laid out again (the jumps follow), then written into the working copy.
    void editRow(const std::function<void(mods::AiBlock&)>& change) {
        const int at = rows_.cursor();
        if (!editable() || at < 0 || at >= int(blocks.size())) return;
        mods::AiBlock b = blocks[size_t(at)];
        change(b);
        pf_ai_instruction made{};
        std::string error;
        if (!b.toInstruction(made, error)) {
            app().status(trEnglish(error), 1);
            inspect();
            return;
        }
        b = mods::AiBlock::from(made);
        std::vector<mods::AiBlock> after = blocks;
        mods::spliceKeepingJumps(after, at, 1, {b}, blocks.front().offset);
        write(after, at);
    }

    void write(const std::vector<mods::AiBlock>& after, int keep) {
        std::string error;
        if (!mods::writeScriptBlocks(bin_.get(), script_, blocks, after, error)) {
            app().status(format(pfe::tr(L"Could not change the script: %ls"), trEnglish(error).c_str()), 2);
            rereadRows(keep);
            return;
        }
        changed();
        rereadRows(keep);
        if (room(script_) < 0) app().status(pfe::tr(L"The script no longer fits its slot: Make Room before you apply"), 1);
    }

    void changed() {
        edited_ = true;
        if (app().main) app().main->invalidate();  // (the rail's dot and the Apply bar)
    }

    void insertRows(const std::vector<pf_ai_instruction>& ins, int at) {
        if (!editable()) return;
        std::vector<mods::AiBlock> add;
        for (const pf_ai_instruction& i : ins) add.push_back(mods::AiBlock::from(i));
        std::vector<mods::AiBlock> after = blocks;
        const int start = blocks.empty() ? pf_ai_bin_script_offset(bin_.get(), script_) + kHeader : blocks.front().offset;
        at = std::clamp(at, 0, int(after.size()));
        mods::spliceKeepingJumps(after, at, 0, add, start);
        write(after, at);
    }

    void addRow() {
        pf_ai_instruction sleep{};
        char why[128] = {};
        if (pf_ai_make_instruction(PF_AI_OP_SLEEP, 0, uint32_t(pf_ai_ticks_per_second() * 10), &sleep, why, int(sizeof why)) != PF_OK) return;
        insertRows({sleep}, rows_.cursor() + 1);
    }

    void removeRow() {
        const int at = rows_.cursor();
        if (!editable() || at < 0 || at >= int(blocks.size())) return;
        std::vector<mods::AiBlock> after = blocks;
        mods::spliceKeepingJumps(after, at, 1, {}, blocks.front().offset);
        write(after, at);
    }

    void addWave() {
        if (!editable()) return;
        std::vector<pf_ai_instruction> wave;
        if (!runWaveWizard(wave)) return;
        // Above the chosen row; with none, above the last (the closing goto, which loops back).
        const int at = rows_.cursor() >= 0 ? rows_.cursor() : std::max(0, int(blocks.size()) - 1);
        insertRows(wave, at);
        app().status(format(pfe::tr(L"Added a wave of %d rows"), int(wave.size())));
    }

    // --------------------------------------------------------------- text, the clipboard, the game's own

    std::string scriptText(const pf_ai_bin* bin) const { return mods::aiString(&pf_ai_bin_script_text, bin, script_); }

    void setText(bool on) {
        text_mode_ = on;
        if (on) fillText();
        visibility();
        invalidate();
    }

    void fillText() {
        text_.setText(bin_ ? widen(scriptText(bin_.get())) : std::wstring());
        text_.setReadOnly(!editable());
        text_.scrollToLine(0);
        checkText();
    }

    // Whether `text` fits the slot; the line that says so or why not.
    bool fits(const std::string& text, std::wstring& line) const {
        const int cap = pf_ai_bin_script_capacity(bin_.get(), script_) - kHeader;
        int bytes = 0;
        char problem[256] = {};
        if (!pf_ai_text_check(text.c_str(), cap, &bytes, problem, int(sizeof problem))) {
            line = trEnglish(problem);
            return false;
        }
        line = format(pfe::tr(L"Fits: %d of %d bytes"), bytes, cap);
        return true;
    }

    void checkText() {
        if (!bin_ || !editable()) {
            textCheck_.setText(pfe::tr(L"This slot has no code of its own to change"));
            textCheck_.setTone(kit::LabelTone::Dim);
            useText_.setEnabled(false);
            return;
        }
        std::wstring line;
        const bool ok = fits(narrow(text_.text()), line);
        textCheck_.setText(line);
        textCheck_.setTone(ok ? kit::LabelTone::Dim : kit::LabelTone::Warn);
        useText_.setEnabled(ok);
    }

    bool setScriptText(const std::string& text) {
        if (pf_ai_bin_set_text(bin_.get(), script_, text.c_str()) != PF_OK) {
            const char* why = pf_ai_bin_last_error(bin_.get());
            app().status(format(pfe::tr(L"Could not use the text: %ls"), trEnglish(why ? why : "").c_str()), 2);
            return false;
        }
        changed();
        rereadRows(0);
        if (text_mode_) fillText();
        return true;
    }

    void useText() {
        std::wstring line;
        const std::string text = narrow(text_.text());
        if (!editable() || !fits(text, line)) return app().status(line, 1);
        if (setScriptText(text)) app().status(format(pfe::tr(L"Replaced %ls with the text"), slotName(script_).c_str()));
    }

    void copyScript() {
        if (!bin_) return;
        const std::string text = scriptText(bin_.get());
        if (SDL_SetClipboardText(text.c_str())) app().status(format(pfe::tr(L"Copied %ls to the clipboard"), slotName(script_).c_str()));
    }

    // RF test 115: the text is checked before it can be used.
    void replaceFromClipboard() {
        if (!editable()) return;
        char* clip = SDL_GetClipboardText();
        const std::string text = clip ? clip : "";
        if (clip) SDL_free(clip);
        std::wstring line;
        if (!fits(text, line)) {
            message(pfe::tr(L"Replace"), format(pfe::tr(L"The text on the clipboard cannot replace this script.\n\n%ls"), line.c_str()));
            return;
        }
        if (!confirm(pfe::tr(L"Replace"), format(pfe::tr(L"Replace %ls with the script on the clipboard?\n\n%ls"), slotName(script_).c_str(), line.c_str()),
                     pfe::tr(L"&Replace")))
            return;
        if (setScriptText(text)) app().status(format(pfe::tr(L"Replaced %ls from the clipboard"), slotName(script_).c_str()));
    }

    void gameScript() {
        if (!bin_ || !stock_ || !editable()) return;
        const std::string text = scriptText(stock_.get());
        std::wstring line;
        if (!fits(text, line)) return app().status(line, 1);
        if (!confirm(pfe::tr(L"Game's Script"), format(pfe::tr(L"Put the game's own script back in %ls? Its rows here are replaced."), slotName(script_).c_str()),
                     pfe::tr(L"&Put Back")))
            return;
        if (setScriptText(text)) app().status(format(pfe::tr(L"Put the game's script back in %ls"), slotName(script_).c_str()));
    }

    // RuneFoundry's Make room: asked, checked against what the scripts say, then held as a change to apply.
    void makeRoom() {
        if (!bin_) return;
        int tight = 0;
        for (int s = 0; s < PF_AI_SLOTS; ++s)
            if (pf_ai_bin_has_script(bin_.get(), s) && !pf_ai_bin_script_empty(bin_.get(), s) && room(s) < kRoomWarning) ++tight;
        if (!confirm(pfe::tr(L"Make Room in ai.bin"),
                     format(pfe::tr(L"Lay this file out again so its scripts can grow?\n\n%d of the 84 scripts have almost no room left. A rebuild packs them "
                                    L"again and rewrites every pointer, which gives each one space to grow.\n\nEvery script moves. Play through any "
                                    L"mission that runs an AI before you publish. Slots that share bytes are given a copy each, so a change to one stops "
                                    L"changing the other."),
                            tight),
                     pfe::tr(L"&Make Room")))
            return;
        pf_ai_rebuild_report report{};
        size_t n = 0;
        pf_status st = PF_OK;
        uint8_t* out = pf_ai_bin_rebuild(bin_.get(), 1, &report, &n, &st);
        if (!out) {
            const char* why = pf_ai_bin_last_error(bin_.get());
            return message(pfe::tr(L"Make Room"), format(pfe::tr(L"The file could not be laid out again.\n\n%ls"), trEnglish(why ? why : "").c_str()), true);
        }
        AiBin after = openBin(std::string(reinterpret_cast<const char*>(out), n));
        pf_buffer_free(out);
        const std::string mismatch = after ? mods::compareRebuilt(bin_.get(), after.get()) : std::string("The rebuilt file does not read back.");
        if (!mismatch.empty()) return message(pfe::tr(L"The rebuild does not match"), trEnglish(mismatch), true);
        bin_ = std::move(after);
        changed();
        rereadRows(rows_.cursor());
        if (text_mode_) fillText();
        app().status(format(pfe::tr(L"Made room in Rez/ai.bin: %d scripts moved and %d slots got their own copy"), report.scripts_moved, report.slots_separated));
    }

    // --------------------------------------------------------------- the slots

    void paintSlot(draw::Canvas& c, int s, draw::Rect r, kit::RowState st) {
        const kit::Theme& t = kit::theme();
        if (st.selected) {
            c.fill(r, t.sel);
            c.fill({r.left, r.top, r.left + kit::px(2), r.bottom}, t.accent);
        } else if (st.hot) {
            c.fill(r, t.rowHot);
        }
        const bool used = bin_ && pf_ai_bin_has_script(bin_.get(), s) && !pf_ai_bin_script_empty(bin_.get(), s);
        const bool changed = used && changedVsGame(s);
        const int meterW = kit::px(44), dot = kit::px(8);
        c.text({r.left + kit::px(8), r.top, r.right - meterW - dot - kit::px(24), r.bottom}, slotName(s),
               !used ? t.dim : changed ? t.good : st.selected ? t.accent : t.text, draw::kMiddle | draw::kEllipsis);
        if (used && !pf_ai_bin_script_is_stub(bin_.get(), s)) {
            // The room: how full the slot is; warn-coloured when it has almost none left.
            const int cap = std::max(1, pf_ai_bin_script_capacity(bin_.get(), s)), usedBytes = pf_ai_bin_script_code_length(bin_.get(), s);
            const int x = r.right - meterW - dot - kit::px(18), y = r.top + r.height() / 2 - kit::px(3);
            c.fill({x, y, x + meterW, y + kit::px(6)}, t.border);
            const int fill = std::clamp(int(int64_t(meterW) * usedBytes / cap), 0, meterW);
            c.fill({x, y, x + fill, y + kit::px(6)}, cap - usedBytes < kRoomWarning ? t.warn : t.accent);
        }
        if (changed) {
            const int dx = r.right - dot - kit::px(8), dy = r.top + (r.height() - dot) / 2;
            c.ellipse({dx, dy, dx + dot, dy + dot}, t.accent, t.accent);
        }
        if (st.focused) c.frame(r, t.accent);
    }

    Document& doc_;
    AiBin bin_, stock_;
    bool edited_ = false, text_mode_ = false, reloading_ = false;
    int script_ = 0, seen_ = 0;
    std::vector<mods::AiBlock> blocks;
    std::vector<mods::AiJumpTarget> aims_, aimChoices_;
    std::vector<int> subjects_;
    const mods::AiBlock* inspecting_ = nullptr;

    kit::ListView slots_, rows_;
    kit::IconButton blocks_, textMode_, addRow_, removeRow_, wave_, copy_, paste_, gameScript_, makeRoom_;
    kit::Label room_, reading_, textCheck_, none_;
    kit::Dropdown action_, subject_, aim_;
    mapwin::NumberField value_{0, int64_t(0xFFFFFFFF)};
    kit::TextField text_;
    kit::Button useText_;
};

}  // namespace

std::unique_ptr<WorkspacePage> makeAiWorkspace(Document& d) { return std::make_unique<AiWorkspace>(d); }

}  // namespace pfapp
