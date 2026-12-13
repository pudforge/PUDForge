#pragma once

// A campaign as the Campaign workspace shows it when the campaign itself is picked (docs/MOD_PROJECTS.md 3.6;
// RuneFoundry's CampaignView: ShowCampaign, BuildArtRows, the act rows, Reset all of it): the picture the campaign
// chooser shows with its pointed-at twin, then each act with its name, its missions and its three pictures (the card
// on the mission list, the title card the game holds while the act's fanfare plays, the briefing splash), and how much
// of the campaign the mod replaces. Each picture is replaced and restored on its own; a pair is written together.
//
// Window-free and tested (Tests/test_mod_workspaces.cpp). C++17: compiled into pf_tests as well as the editor library.

#include <optional>
#include <string>
#include <vector>

#include "mods/art_edits.h"
#include "mods/mod_project.h"
#include "mods/project_data.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {

// The faint copy of the campaign picture is made from the one the pointer rests on, at this alpha. RuneFoundry's
// UnhoveredAlpha: set by eye against the game, higher than the four pairs' measured 40 to 62 %, because those are
// separate drawings and the copy only has to read as "not selected".
constexpr double kUnhoveredAlpha = 0.8;

// One replaceable picture: a frame of a sheet (frame and atlas set) or a whole file.
struct CampaignPicture {
    std::string label;  // English: "Campaign mission list card"
    std::string path;   // the file a replacement writes (for a frame: its sheet)
    std::string frame, atlas;
    bool inSheet() const { return !frame.empty() && !atlas.empty(); }
    MediaItem asMedia() const;
};

// A place on the page: one picture, or the campaign picture with its pointed-at twin (`pair`), replaced as one.
struct CampaignArtSlot {
    CampaignPicture picture;
    std::optional<CampaignPicture> pair;  // the pointed-at one; `picture` is the faint one the chooser shows at rest
    std::string note;                     // English; empty: none ("Shared with the other human campaign.")
    // The pictures a restore puts back.
    std::vector<CampaignPicture> all() const;
};

// The campaign picture (act 0), or one act.
struct CampaignArtRow {
    int act = 0;
    std::string label;     // English: "Campaign picture", "Act 2"
    std::string titleKey;  // the act's name in the language file ("human_act_2"); empty for the campaign picture
    std::vector<int> missions;
    std::vector<CampaignArtSlot> slots;
};

// `campaign`: "human", "orc", "xhuman", "xorc". Empty for any other.
std::vector<CampaignArtRow> campaignArtRows(const std::string& campaign);

// What the page shows of a slot: a thumbnail of each picture (at most `thumbWidth` wide), its size in the game, and
// whether the project's copy differs from the game's where the picture is.
struct SlotView {
    RgbaPicture thumb, pairThumb;
    int width = 0, height = 0;  // 0: this build of the game has no such picture
    bool changed = false;
};

// Reads every slot of the rows, each sheet once (the campaign sheets are 27 and 28 MB): the project's copy and, where
// the project has one, the game's to compare. One SlotView per slot, rows in order.
std::vector<SlotView> readCampaignArt(const ModProject& project, const GameFiles& game, const std::vector<CampaignArtRow>& rows, int thumbWidth);

// A picture (any format the core reads: PNG) in a slot, scaled to the size the game has it. A pair: the picture as is
// where the pointer rests and faded where it does not, both in one write of their sheet.
bool replaceCampaignPicture(const ModProject& project, const GameFiles& game, const CampaignArtSlot& slot, const std::string& pictureBytes,
                            std::vector<ArtWrite>& out, std::string& error);
// The game's pixels back: a frame drawn back into the project's sheet (its other frames left alone), a whole file as
// the game's bytes (writeArt then drops the override). Frames of one sheet are one write.
bool restoreCampaignPictures(const ModProject& project, const GameFiles& game, const std::vector<CampaignPicture>& pictures,
                             std::vector<ArtWrite>& out, std::string& error);

// ------------------------------------------------------------------ missions and acts

// The mission numbers (from 1) of a campaign (by index, pf_w2r_campaign_find) whose map or briefing recordings the
// project replaces.
std::vector<int> replacedMissions(const ModProject& project, int campaign, const pf_game_strings* stock);
// "missions 1 to 4 · 2 of 4 replaced"; English.
std::string actCoverage(const std::string& campaign, int act, const std::vector<int>& replaced);
// How much of the campaign the mod replaces, said so that nobody learns it by playing (the game plays every mission
// whatever a mod does): "Replaces missions 1 to 3. Missions 4 to 14 are the game's own and play after yours."; English.
std::string campaignCoverage(const std::string& campaignTitle, int missionCount, const std::vector<int>& replaced);

// The closing screen's pages after the last mission (the language file decides how many).
struct EpiloguePage {
    int number = 0;
    std::string key, speech;
};
std::vector<EpiloguePage> epiloguePages(int campaign, const pf_game_strings* stock);

// Puts the game's wording of one key back into `mod` (removed when the game has none); false when it was already.
bool restoreTextKey(pf_game_strings* mod, const pf_game_strings* stock, const std::string& key);

}  // namespace pfe::mods
