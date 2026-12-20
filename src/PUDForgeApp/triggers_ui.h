#pragma once
// The Triggers workspace of a map (triggers_workspace.cpp): its triggers, locations, variables and settings, the form
// of rows they are edited in (triggers_form.cpp), the locations on the map, and the save's check (triggers_map.cpp).
// The rules are window-free in PUDForgeEditor/triggers.*.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "triggers.h"

namespace pfapp {

// ------------------------------------------------------------------ the form

// One row of a form: a field of a block, or one of the document's own (the same kinds serve both).
struct FormRow {
    enum class Kind { Field, Note, Heading, Buttons };
    Kind kind = Kind::Field;
    pfe::triggers::Field field;
    // The user changed the field. A text gives each keystroke, unless `whenLeft`: then its text when the field is left
    // or Enter is pressed (a name that others refer to is not renamed letter by letter).
    std::function<void(const pfe::triggers::Value&)> change;
    bool whenLeft = false;
    std::wstring text, tip;  // Note, Heading; the field's tooltip
    bool warn = false;       // a note in the warning color
    std::vector<std::pair<std::wstring, std::function<void()>>> buttons;
};

FormRow noteRow(std::wstring text, bool warn = false);
FormRow headingRow(std::wstring text);
FormRow buttonRow(std::vector<std::pair<std::wstring, std::function<void()>>> buttons);
FormRow textRow(const wchar_t* label, const std::string& value, size_t maxLength, std::function<void(const std::string&)> change, bool lines = false);
FormRow numberRow(const wchar_t* label, int64_t value, int64_t lo, int64_t hi, std::function<void(int64_t)> change);
FormRow checkRow(const wchar_t* label, bool on, std::function<void(bool)> change);
FormRow choiceRow(const wchar_t* label, std::vector<std::wstring> names, int chosen, std::function<void(int)> change);

// The rows as controls, label at the left. The content of a ScrollView: it sets its own height to what the rows take.
class FormView : public draw::View {
public:
    FormView();
    ~FormView() override;
    // New rows. The row that has the keyboard keeps it when the new rows have one at its place.
    void setRows(std::vector<FormRow> rows);
    void resized() override;

private:
    struct Control;
    void place();
    std::vector<std::unique_ptr<Control>> rows_;
    bool placing_ = false;
};

// ------------------------------------------------------------------ the workspace

enum TriggersTab { kTriggersTab, kLocationsTab, kVariablesTab, kTriggerSettingsTab, kTriggersTabCount };

class TriggersView : public draw::View {
public:
    virtual void setTab(int tab) = 0;
    // The map may have changed (an undo, another workspace): read its triggers again when they did.
    virtual void sync() = 0;
    virtual void focusList() = 0;
    // Selects what a checker's pointer names ("/triggers/3/actions/0"), or a location by its number.
    virtual void showAt(const std::string& pointer) = 0;
    virtual void showLocation(int id) = 0;
};
std::unique_ptr<TriggersView> makeTriggersView(Document& d);
std::wstring triggersTabName(int tab);
int triggersTabIcon(int tab);

// Opens the workspace at a tab (workspace_view.cpp); the view, to select something in it. Null: no map.
TriggersView* showTriggers(int tab);

// ------------------------------------------------------------------ the map's triggers

// The document of the map as it is now; null: none, or one that cannot be read.
std::shared_ptr<const pfe::triggers::Document> mapTriggers(const Document& d);
// Puts a document in the map as an undo step of that name (`sameStep`: in the step before it, for typing). An empty
// one takes the section out. The views are told. False: the map had no triggers and the user kept it a standard map
// (confirmTriggerMap), so nothing changed.
bool storeTriggers(Document& d, const pfe::triggers::Document& doc, const char* step, bool sameStep = false);
// Asks before a standard map becomes a triggers map, which the game opens only with the Triggers plugin; "Do not ask
// again" is kTriggerMapAsk. True: go on. (The UI calls it the W2R version.)
bool confirmTriggerMap();
inline constexpr const char* kTriggerMapAsk = "Triggers/AskTriggerMap";
// What a map's trigger section holds, for a question about removing it: "3 triggers, 2 locations".
std::wstring triggerContents(pf_map* map);
// Makes a rectangle of tiles the location `id`'s (0: a new one). Returns its number, 0 when all are taken.
// -1: the map had no triggers and the user kept it a standard map.
int setLocationRect(Document& d, int id, int left, int top, int right, int bottom);

// The map's file, as each way of saving writes it: the regions right, the triggers checked (EDT-02: a document the
// engine refuses is not saved, and the question offers to show what is wrong). False: not saved, and the user knows.
bool mapFileBytes(Document& d, std::string& out);

}  // namespace pfapp
