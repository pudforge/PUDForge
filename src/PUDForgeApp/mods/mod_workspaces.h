#pragma once
// A mod project's data and art workspaces (docs/MOD_PROJECTS.md 3.6, phase 6): Units and Upgrades
// (dat_workspace.cpp), AI Scripts (ai_workspace.cpp, wave_wizard.cpp), Icons, Sprites and Media
// (icons_workspace.cpp, sprites_workspace.cpp, media_workspace.cpp). The rules are window-free in
// PUDForgeEditor/mods/dat_table.*, ai_blocks.* and art_edits.*.
//
// Units, Upgrades and AI Scripts hold a working copy, as the map's Data workspace does: Apply writes it to the
// project as one step of its history, Revert drops it, and the rail's dot shows while it holds changes. Icons, Sprites
// and Media write each action at once, one step each, as Files does (StarDraft's DAT-I4).

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "canvas.h"
#include "icon_button.h"
#include "mods/art_edits.h"
#include "mods/project_data.h"
#include "mods/project_tab.h"

namespace pfapp {

// The game's files a project starts from: the Remastered install's data, the vault's originals first.
pfe::mods::GameFiles projectGameFiles();

std::unique_ptr<WorkspacePage> makeDatWorkspace(Document& d, int kind);  // PF_DAT_UNITS or PF_DAT_UPGRADES
std::unique_ptr<WorkspacePage> makeAiWorkspace(Document& d);
std::unique_ptr<draw::View> makeIconsWorkspace(Document& d);
std::unique_ptr<draw::View> makeSpritesWorkspace(Document& d);
std::unique_ptr<draw::View> makeMediaWorkspace(Document& d);

// Add Wave (wave_wizard.cpp): the instructions of one attack wave; false when cancelled.
bool runWaveWizard(std::vector<pf_ai_instruction>& out);

// A change to the project as one step of its history: `run` fills `error` (English) when it fails. Says `done` in the
// status bar, or why not; the other pages read the files again.
bool projectChange(Document& d, const std::string& name, const std::vector<std::string>& paths,
                   const std::function<bool(std::string&)>& run, const std::wstring& done);
// The art an action made (art_edits.h), written as one step.
bool projectArtChange(Document& d, const std::string& name, const std::vector<pfe::mods::ArtWrite>& writes, const std::wstring& done);

// A boxed icon button of a workspace's bar: its UI icon, its tooltip (English, as pfe::tr takes it), run after the click.
void workspaceButton(draw::View& parent, ui::kit::IconButton& b, int icon, const wchar_t* tip, std::function<void()> run);
// Enables or grays a button, repainting only on a change (the bars set theirs at each paint).
void enableButton(ui::kit::IconButton& b, bool on);

// A picture of the editor library's as the canvas's pixels.
void toBitmap(const pfe::mods::RgbaPicture& p, draw::Bitmap& out);
// (file_preview.cpp's)
bool loadPicture(const std::filesystem::path& file, draw::Bitmap& out);
void paintFitted(draw::Canvas& c, draw::Bitmap& b, draw::Rect box);

// An English line of the editor library's, in the language in use.
std::wstring trEnglish(const std::string& english);

}  // namespace pfapp
