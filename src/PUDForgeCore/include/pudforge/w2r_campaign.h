/*
 * PUDForge core: the Remastered campaigns — missions and the files and text
 * keys each is made of, acts, closing screens — and which sounds each unit
 * and building plays. Campaigns are named by id: "human", "orc", "xhuman",
 * "xorc". Strings out follow `pf_sprite_path`: up to `cap` bytes with the
 * terminator, the full length returned, -1 when there is nothing.
 */

#ifndef PUDFORGE_W2R_CAMPAIGN_H
#define PUDFORGE_W2R_CAMPAIGN_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PF_W2R_ACTS 4
#define PF_W2R_CAMPAIGN_MISSIONS 14
#define PF_W2R_CAMPAIGN_TEXT "Strings/enUS.json"

PF_API int pf_w2r_campaign_count(void);
/** Index of a campaign id, or -1. */
PF_API int pf_w2r_campaign_find(const char *id);
PF_API const char *pf_w2r_campaign_id(int campaign);
PF_API const char *pf_w2r_campaign_title(int campaign);        /* "Human" */
PF_API const char *pf_w2r_campaign_collection(int campaign);   /* "Tides of Darkness" */
PF_API const char *pf_w2r_campaign_key_prefix(int campaign);
PF_API int pf_w2r_campaign_mission_count(int campaign);
/** The most briefing pages any of its missions has. */
PF_API int pf_w2r_campaign_max_pages(int campaign);

/** "Campaign/Human/HUMAN01.PUD"; missions count from 1. */
PF_API int pf_w2r_mission_map_path(int campaign, int mission, char *out, int cap);
/** "Speech/Hum_1_2.wav", or the expansion's "Speech/War2x/Hum1_2.wav". */
PF_API int pf_w2r_mission_speech_path(int campaign, int mission, int page, char *out, int cap);
/** The slot in the executable's 52-entry table, which interleaves the races. */
PF_API int pf_w2r_mission_exe_slot(int campaign, int mission);

typedef enum pf_w2r_mission_key_kind {
  PF_W2R_KEY_NAME = 0,
  PF_W2R_KEY_OBJECTIVES = 1,
  PF_W2R_KEY_SUMMARY = 2     /* the recap on the mission list, not the briefing */
} pf_w2r_mission_key_kind;  /* (not pf_w2r_mission_key: C has one namespace for that and the function) */

PF_API int pf_w2r_mission_key(int campaign, int mission, int which, char *out, int cap);
/** A briefing page's text key, "human_1_2". */
PF_API int pf_w2r_mission_page_key(int campaign, int mission, int page, char *out, int cap);

/** Whether the language file has a key. Supplied by the host, which holds the file. */
typedef int (*pf_w2r_has_key)(const char *key, void *context);

/**
 * The briefing pages a mission really has, read from the language file:
 * Human 6 has one where Human 5 has two. A NULL `has_key` assumes every page
 * up to the campaign's most. Returns the count, fills page numbers.
 */
PF_API int pf_w2r_mission_pages(int campaign, int mission, pf_w2r_has_key has_key,
                                void *context, int *pages, int cap);
/** The closing screen's pages after the last mission (0x52ab81); 0 with no `has_key`. */
PF_API int pf_w2r_epilogue_pages(int campaign, pf_w2r_has_key has_key, void *context);
PF_API int pf_w2r_epilogue_key(int campaign, int page, char *out, int cap);
PF_API int pf_w2r_epilogue_speech_path(int campaign, int page, char *out, int cap);

/** The act a mission belongs to (table 0x8caec0), or 0. Acts are uneven. */
PF_API int pf_w2r_act_of(const char *campaign, int mission);
PF_API int pf_w2r_missions_in_act(const char *campaign, int act, int *missions, int cap);
/** "missions 5 to 7", or "mission 3". */
PF_API int pf_w2r_act_range(const char *campaign, int act, char *out, int cap);
/** The language key of an act's name, "human_act_1" (the map frame is human_act1). */
PF_API int pf_w2r_act_title_key(const char *campaign, int act, char *out, int cap);

/* ---------------------------------------------------------------- sounds */

typedef enum pf_w2r_sound_kind {
  PF_W2R_SOUND_READY = 0,        /* finished training */
  PF_W2R_SOUND_ACKNOWLEDGE = 1,  /* given an order */
  PF_W2R_SOUND_SELECT = 2,
  PF_W2R_SOUND_ANNOYED = 3,      /* selected over and over */
  PF_W2R_SOUND_WORK_DONE = 4,
  PF_W2R_SOUND_HELP = 5,         /* under attack */
  PF_W2R_SOUND_DEATH = 6
} pf_w2r_sound_kind;

#define PF_W2R_FIRST_BUILDING_TYPE 58

/** The sounds a unit plays, in the order a player meets them: file names, not paths. */
PF_API int pf_w2r_unit_sound_count(int unit);
PF_API const char *pf_w2r_unit_sound_file(int unit, int i);
PF_API int pf_w2r_unit_sound_kind(int unit, int i);
/** 1 when anything is known about a unit's sounds. */
PF_API int pf_w2r_unit_sound_known(int unit);
/** The speaker a unit answers in ("Knight"), shared on purpose: a Paladin rides a Knight. */
PF_API const char *pf_w2r_unit_voice(int unit);
/** Its folder under Gamesfx/. */
PF_API const char *pf_w2r_unit_voice_folder(int unit);

/** The noise a building makes, or NULL: most make none of their own. */
PF_API const char *pf_w2r_building_sound_file(int unit);
/** Its id in the sound registry (orc sits 0x163 above human), or -1. */
PF_API int pf_w2r_building_sound_id(int unit);
PF_API const char *pf_w2r_building_sound_label(int unit);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_CAMPAIGN_H */
