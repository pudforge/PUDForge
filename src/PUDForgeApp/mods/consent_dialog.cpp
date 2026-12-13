// PUDForge's own question before it changes a running game (docs/MOD_PROJECTS.md 3.10; RuneFoundry's
// CampaignRulesConsent, its words with PUDForge's name). Asked here even when RuneFoundry was told yes: a different
// program writing into the game is a different question. The answer is remembered only when the player asks for it
// ("allow" or "skip" in Mods/CampaignRulesConsent); Options > General shows it and can forget it. Skip is the default
// button: closing the window, Esc and Enter all decline.

#include "app.h"
#include "app_commands.h"
#include "dialogs.h"
#include "mods/mods_app.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {
namespace mods = pfe::mods;

mods::Consent askCampaignConsent(bool watches) {
    App& a = app();
    const mods::Consent remembered = mods::consentFromText(a.text(mods::kConsentSetting));
    if (remembered != mods::Consent::Ask) return remembered;
    std::wstring text = pfe::tr(L"This mod changes campaign rules.\n\nA mission's victory condition is not in any file PUDForge can replace. It is a "
                                L"number inside the game's program file, and the game refuses to start if that file is edited. So to change it, "
                                L"PUDForge writes the number into the game's memory while it is running.");
    if (watches)
        text += L"\n\n" + std::wstring(pfe::tr(L"This mod also has mission rules its author wrote. For those, PUDForge reads the running game a few times "
                                                L"a second, and when the rules are met it sets one number that tells the game the mission is over. It "
                                                L"writes nothing to disk, and it works in the single-player campaign only."));
    text += L"\n\n" + std::wstring(pfe::tr(L"What you should know")) + L"\n" +
            pfe::tr(L"• Warcraft II Remastered includes Blizzard's Warden anti-cheat. It starts with the game, in single-player too.\n"
                    L"• The game signs in to Battle.net, so this happens while your account is connected.\n"
                    L"• Modifying a running Blizzard game is against the end-user agreement. Nobody outside Blizzard can tell you what it does "
                    L"or does not detect, and that can change at any time.\n"
                    L"• The risk, whatever it is, lands on your Battle.net account.");
    text += L"\n\n" + std::wstring(pfe::tr(L"What PUDForge actually does")) + L"\n" +
            pfe::tr(L"• Writes two-byte numbers into a table of campaign settings. No program code is changed, and nothing of PUDForge's is "
                    L"loaded into the game.\n"
                    L"• Refuses to write at all unless the game is the exact build it knows, so a game update means the feature stops rather "
                    L"than writing somewhere unknown.\n"
                    L"• Nothing on disk is altered, and closing the game undoes it.");
    text += L"\n\n" + std::wstring(pfe::tr(L"Skipping changes the campaign rules only. Everything else still applies: art, sounds, units, maps and text."));
    bool remember = false;
    const int r = askWithCheck(pfe::tr(L"Before this mod changes the campaign"), text,
                               {{pfe::tr(L"Change Them &Anyway"), 1}, {pfe::tr(L"&Skip the Campaign Rules"), 0, true, true}},
                               pfe::tr(L"Remember my choice and stop asking"), remember, MsgIcon::Warning);
    const mods::Consent answer = r == 1 ? mods::Consent::Allow : mods::Consent::Skip;
    if (remember && !a.settingsOff) a.setText(mods::kConsentSetting, mods::consentText(answer));
    a.log(answer == mods::Consent::Allow ? L"Mods: allowed campaign rules for this launch" : L"Mods: skipped campaign rules for this launch");
    return answer;
}

namespace {

void addConsentCommands() {
    // The question itself, from the menu: so the player can read it before a mod needs it (and a snapshot can draw it).
    defineCommand("game.campaignConsent", "Campaign &Rules Permission...", "Game", {}, [] {
        App& a = app();
        const std::string was = a.text(mods::kConsentSetting);
        if (!a.settingsOff) a.setText(mods::kConsentSetting, "");
        const mods::Consent c = askCampaignConsent(true);
        if (a.text(mods::kConsentSetting).empty() && !a.settingsOff) a.setText(mods::kConsentSetting, was);  // (not remembered: as before)
        a.status(c == mods::Consent::Allow ? pfe::tr(L"Allowed campaign rules") : pfe::tr(L"Skipped campaign rules"));
    }, [] { return true; });
}

MoreCommands reg(addConsentCommands);

}  // namespace

}  // namespace pfapp
