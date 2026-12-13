#include "mods/campaign_art.h"

#include <algorithm>
#include <map>
#include <memory>

#include "mods/mission_reset.h"

namespace pfe::mods {

namespace {

struct ImageFree {
    void operator()(pf_w2r_image* i) const { pf_w2r_image_free(i); }
};
struct AtlasFree {
    void operator()(pf_w2r_atlas* a) const { pf_w2r_atlas_free(a); }
};
using Image = std::unique_ptr<pf_w2r_image, ImageFree>;
using Atlas = std::unique_ptr<pf_w2r_atlas, AtlasFree>;

Image openImage(const std::string& png) {
    if (png.empty()) return nullptr;
    return Image(pf_w2r_image_decode_png(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
}

Atlas openAtlas(const std::string& json) {
    if (json.empty()) return nullptr;
    pf_status st = PF_OK;
    return Atlas(pf_w2r_atlas_open(json.data(), json.size(), &st));
}

std::string encodePng(const pf_w2r_image* image) {
    size_t n = 0;
    uint8_t* b = pf_w2r_image_encode_png(image, &n);
    std::string out(reinterpret_cast<const char*>(b), b ? n : 0);
    if (b) pf_buffer_free(b);
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

// The sheets and frame tables a reading or a write needs, each decoded once: the project's copy, and the game's.
class Sheets {
  public:
    Sheets(const ModProject& project, const GameFiles& game) : project_(project), game_(game) {}

    pf_w2r_image* mine(const std::string& path) { return get(mine_, path, false); }
    pf_w2r_image* stock(const std::string& path) { return get(stock_, path, true); }

    // The picture's rectangle: its frame in the sheet (by the project's table), or the whole file.
    bool rect(const CampaignPicture& p, pf_w2r_rect& out) {
        if (!p.inSheet()) {
            pf_w2r_image* image = mine(p.path);
            if (!image) return false;
            out = {0, 0, pf_w2r_image_width(image), pf_w2r_image_height(image)};
            return true;
        }
        auto it = atlases_.find(lower(p.atlas));
        if (it == atlases_.end()) {
            std::string json;
            Atlas a = readProjectOrStock(project_, game_, p.atlas, json) ? openAtlas(json) : nullptr;
            it = atlases_.emplace(lower(p.atlas), std::move(a)).first;
        }
        pf_w2r_frame f{};
        if (!it->second || !pf_w2r_atlas_find(it->second.get(), p.frame.c_str(), &f)) return false;
        out = f.rect;
        return true;
    }

  private:
    pf_w2r_image* get(std::map<std::string, Image>& in, const std::string& path, bool stockOnly) {
        auto it = in.find(lower(path));
        if (it != in.end()) return it->second.get();
        std::string bytes;
        const bool ok = stockOnly ? game_.readStock(path, bytes) : readProjectOrStock(project_, game_, path, bytes);
        return in.emplace(lower(path), ok ? openImage(bytes) : nullptr).first->second.get();
    }

    const ModProject& project_;
    const GameFiles& game_;
    std::map<std::string, Image> mine_, stock_;
    std::map<std::string, Atlas> atlases_;
};

bool fitsIn(const pf_w2r_image* image, const pf_w2r_rect& r) {
    return image && r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 && r.x + r.w <= pf_w2r_image_width(image) &&
           r.y + r.h <= pf_w2r_image_height(image);
}

bool thumbnail(const pf_w2r_image* sheet, const pf_w2r_rect& r, int maxWidth, RgbaPicture& out) {
    if (!fitsIn(sheet, r)) return false;
    Image cut(pf_w2r_image_cut(sheet, r));
    if (!cut) return false;
    if (maxWidth > 0 && r.w > maxWidth) {
        const int h = std::max(1, int(int64_t(r.h) * maxWidth / r.w));
        Image small(pf_w2r_image_scaled(cut.get(), maxWidth, h));
        return pictureFromImage(small.get(), out);
    }
    return pictureFromImage(cut.get(), out);
}

// The game's pixels where a picture is: a frame compared over its rectangle, a whole file as a whole.
bool differs(const ModProject& project, Sheets& sheets, const CampaignPicture& p, const pf_w2r_rect& r) {
    if (!project.hasOverride(p.path)) return false;
    pf_w2r_image *a = sheets.mine(p.path), *b = sheets.stock(p.path);
    if (!a || !b) return a != b;
    if (!p.inSheet() && (pf_w2r_image_width(a) != pf_w2r_image_width(b) || pf_w2r_image_height(a) != pf_w2r_image_height(b))) return true;
    return !fitsIn(b, r) || !pf_w2r_image_same_area(a, b, r);
}

// The act's missions that the campaign has: the act table is laid out for fourteen, and the expansion's two
// campaigns end at twelve, so its last act read "missions 10 to 14".
std::vector<int> actMissions(const std::string& campaign, int act) {
    int in[PF_W2R_CAMPAIGN_MISSIONS];
    const int n = std::max(0, std::min(PF_W2R_CAMPAIGN_MISSIONS, pf_w2r_missions_in_act(campaign.c_str(), act, in, PF_W2R_CAMPAIGN_MISSIONS)));
    const int count = pf_w2r_campaign_mission_count(pf_w2r_campaign_find(campaign.c_str()));
    std::vector<int> out;
    for (int i = 0; i < n; ++i)
        if (in[i] <= count) out.push_back(in[i]);
    return out;
}

std::string rangeText(const std::vector<int>& m) {
    if (m.empty()) return "no missions";
    if (m.size() == 1) return "mission " + std::to_string(m[0]);
    return "missions " + std::to_string(m.front()) + " to " + std::to_string(m.back());
}

}  // namespace

MediaItem CampaignPicture::asMedia() const {
    MediaItem m;
    m.kind = MediaKind::Picture;
    m.label = label;
    m.path = path;
    m.frame = frame;
    m.atlas = atlas;
    return m;
}

std::vector<CampaignPicture> CampaignArtSlot::all() const {
    std::vector<CampaignPicture> out{picture};
    if (pair) out.push_back(*pair);
    return out;
}

std::vector<CampaignArtRow> campaignArtRows(const std::string& campaign) {
    std::vector<CampaignArtRow> rows;
    if (pf_w2r_campaign_find(campaign.c_str()) < 0) return rows;
    pf_w2r_pictures* list = pf_w2r_pictures_campaign(campaign.c_str());
    if (!list) return rows;
    std::vector<CampaignPicture> pictures;
    for (int i = 0; i < pf_w2r_pictures_count(list); ++i) {
        const auto text = [](const char* s) { return std::string(s ? s : ""); };
        pictures.push_back({text(pf_w2r_picture_label(list, i)), text(pf_w2r_picture_image(list, i)), text(pf_w2r_picture_frame(list, i)),
                            text(pf_w2r_picture_atlas(list, i))});
    }
    pf_w2r_pictures_free(list);
    // The chooser picture and its pointed-at twin first (pf_w2r_pictures_campaign's order), then three to an act.
    size_t at = 0;
    if (pictures.size() >= 2 && pictures[1].frame == pictures[0].frame + "_hovered") {
        CampaignArtRow r;
        r.label = "Campaign picture";
        CampaignArtSlot s;
        s.picture = pictures[0];
        s.pair = pictures[1];
        r.slots.push_back(s);
        rows.push_back(r);
        at = 2;
    }
    const bool orc = campaign.size() >= 3 && campaign.compare(campaign.size() - 3, 3, "orc") == 0;
    for (int act = 1; act <= PF_W2R_ACTS && at < pictures.size(); ++act) {
        CampaignArtRow r;
        r.act = act;
        r.label = "Act " + std::to_string(act);
        char key[64] = {};
        pf_w2r_act_title_key(campaign.c_str(), act, key, sizeof key);
        r.titleKey = key;
        r.missions = actMissions(campaign, act);
        for (int k = 0; k < 3 && at < pictures.size(); ++k) {
            CampaignArtSlot s;
            s.picture = pictures[at++];
            // Eight splashes ship, not sixteen: a race's two campaigns show the same one.
            if (s.picture.label == "Briefing splash") {
                s.note = "Shown before " + rangeText(r.missions) + ". Shared with the other " + (orc ? "orc" : "human") + " campaign.";
            }
            r.slots.push_back(s);
        }
        rows.push_back(r);
    }
    return rows;
}

std::vector<SlotView> readCampaignArt(const ModProject& project, const GameFiles& game, const std::vector<CampaignArtRow>& rows, int thumbWidth) {
    Sheets sheets(project, game);
    std::vector<SlotView> out;
    for (const CampaignArtRow& row : rows)
        for (const CampaignArtSlot& slot : row.slots) {
            SlotView v;
            pf_w2r_rect r{};
            if (sheets.rect(slot.picture, r) && fitsIn(sheets.mine(slot.picture.path), r)) {
                v.width = r.w, v.height = r.h;
                thumbnail(sheets.mine(slot.picture.path), r, thumbWidth, v.thumb);
                v.changed = differs(project, sheets, slot.picture, r);
            }
            if (slot.pair) {
                pf_w2r_rect pr{};
                if (sheets.rect(*slot.pair, pr)) {
                    thumbnail(sheets.mine(slot.pair->path), pr, thumbWidth, v.pairThumb);
                    // Either half being the mod's makes the pair the mod's: they are written together and read as one.
                    v.changed = v.changed || differs(project, sheets, *slot.pair, pr);
                }
            }
            out.push_back(std::move(v));
        }
    return out;
}

bool replaceCampaignPicture(const ModProject& project, const GameFiles& game, const CampaignArtSlot& slot, const std::string& pictureBytes,
                            std::vector<ArtWrite>& out, std::string& error) {
    Image picture = openImage(pictureBytes);
    if (!picture) return error = "That file is not a PNG picture this program reads.", false;
    const CampaignPicture& p = slot.picture;
    if (!p.inSheet()) {
        // A whole file: scaled to the size the game ships it, in its format (an act backdrop is RGB).
        std::string bytes;
        Image target = readProjectOrStock(project, game, p.path, bytes) ? openImage(bytes) : nullptr;
        if (!target) return error = "The game has no " + p.path + ".", false;
        const pf_w2r_rect all{0, 0, pf_w2r_image_width(target.get()), pf_w2r_image_height(target.get())};
        const pf_w2r_image* pics[] = {picture.get()};
        pf_w2r_image_replace_frames(target.get(), pics, &all, 1);
        out.push_back({p.path, encodePng(target.get())});
        return true;
    }
    Sheets sheets(project, game);
    pf_w2r_rect r{}, pr{};
    pf_w2r_image* sheet = sheets.mine(p.path);
    if (!sheet || !sheets.rect(p, r)) return error = "This build of the game has no " + p.label + ".", false;
    std::vector<const pf_w2r_image*> pics;
    std::vector<pf_w2r_rect> rects;
    Image faded;
    if (slot.pair && lower(slot.pair->path) == lower(p.path) && sheets.rect(*slot.pair, pr)) {
        // Both halves in one pass: two rewrites of the one sheet kept only the second.
        faded.reset(pf_w2r_image_faded(picture.get(), kUnhoveredAlpha));
        pics = {picture.get(), faded ? faded.get() : picture.get()};
        rects = {pr, r};
    } else {
        pics = {picture.get()};
        rects = {r};
    }
    pf_w2r_image_replace_frames(sheet, pics.data(), rects.data(), int(pics.size()));
    out.push_back({p.path, encodePng(sheet)});
    return true;
}

bool restoreCampaignPictures(const ModProject& project, const GameFiles& game, const std::vector<CampaignPicture>& pictures, std::vector<ArtWrite>& out,
                             std::string& error) {
    Sheets sheets(project, game);
    std::map<std::string, std::pair<std::string, std::vector<CampaignPicture>>> bySheet;  // (frames of a sheet: one write)
    for (const CampaignPicture& p : pictures) {
        if (!project.hasOverride(p.path)) continue;
        if (!p.inSheet()) {
            // The game's bytes, which writeArt turns into no override at all.
            std::string stock;
            if (!game.readStock(p.path, stock)) return error = "The game has no " + p.path + ".", false;
            out.push_back({p.path, stock});
            continue;
        }
        auto& entry = bySheet[lower(p.path)];
        entry.first = p.path;
        entry.second.push_back(p);
    }
    for (auto& [key, entry] : bySheet) {
        (void)key;
        pf_w2r_image *mine = sheets.mine(entry.first), *stock = sheets.stock(entry.first);
        if (!mine || !stock) return error = "The game has no " + entry.first + ".", false;
        std::vector<Image> cuts;
        std::vector<const pf_w2r_image*> pics;
        std::vector<pf_w2r_rect> rects;
        for (const CampaignPicture& p : entry.second) {
            pf_w2r_rect r{};
            if (!sheets.rect(p, r) || !fitsIn(stock, r)) continue;
            cuts.emplace_back(pf_w2r_image_cut(stock, r));
            if (!cuts.back()) continue;
            pics.push_back(cuts.back().get());
            rects.push_back(r);
        }
        if (pics.empty()) continue;
        pf_w2r_image_replace_frames(mine, pics.data(), rects.data(), int(pics.size()));
        out.push_back({entry.first, encodePng(mine)});
    }
    return true;
}

// ------------------------------------------------------------------ missions and acts

std::vector<int> replacedMissions(const ModProject& project, int campaign, const pf_game_strings* stock) {
    std::vector<int> out;
    for (int m = 1; m <= pf_w2r_campaign_mission_count(campaign); ++m) {
        const std::vector<std::string> files = missionFiles(campaign, m, stock);
        if (std::any_of(files.begin(), files.end(), [&](const std::string& f) { return project.hasOverride(f); })) out.push_back(m);
    }
    return out;
}

std::string actCoverage(const std::string& campaign, int act, const std::vector<int>& replaced) {
    const std::vector<int> in = actMissions(campaign, act);
    const int n = int(in.size());
    const int mine = int(std::count_if(in.begin(), in.end(), [&](int m) { return std::find(replaced.begin(), replaced.end(), m) != replaced.end(); }));
    std::string s = rangeText(in) + " · ";
    if (mine == 0) return s + "none replaced";
    if (mine == n) return s + "all replaced";
    return s + std::to_string(mine) + " of " + std::to_string(n) + " replaced";
}

std::string campaignCoverage(const std::string& title, int count, const std::vector<int>& replaced) {
    const int n = int(replaced.size());
    if (n == 0) return "This mod replaces none of the " + title + " campaign's " + std::to_string(count) + " missions yet.";
    // Only an unbroken run from the first has one place where the game takes over.
    const bool run = replaced.front() == 1 && replaced.back() == n;
    if (run && n < count)
        return "Replaces missions 1 to " + std::to_string(n) + ". Missions " + std::to_string(n + 1) + " to " + std::to_string(count) +
               " are the game's own and play after yours.";
    if (run) return "Replaces all " + std::to_string(count) + " missions.";
    return "Replaces " + std::to_string(n) + " of " + std::to_string(count) + " missions. The rest are the game's own.";
}

std::vector<EpiloguePage> epiloguePages(int campaign, const pf_game_strings* stock) {
    std::vector<EpiloguePage> out;
    if (!stock) return out;
    const auto has = [](const char* key, void* ctx) { return pf_game_strings_get(static_cast<const pf_game_strings*>(ctx), key) != nullptr ? 1 : 0; };
    const int n = pf_w2r_epilogue_pages(campaign, +has, const_cast<pf_game_strings*>(stock));
    for (int page = 1; page <= n; ++page) {
        EpiloguePage p;
        p.number = page;
        char key[96] = {}, speech[260] = {};
        pf_w2r_epilogue_key(campaign, page, key, sizeof key);
        pf_w2r_epilogue_speech_path(campaign, page, speech, sizeof speech);
        p.key = key, p.speech = speech;
        out.push_back(p);
    }
    return out;
}

bool restoreTextKey(pf_game_strings* mod, const pf_game_strings* stock, const std::string& key) {
    if (!mod) return false;
    const char* want = stock ? pf_game_strings_get(stock, key.c_str()) : nullptr;
    const char* now = pf_game_strings_get(mod, key.c_str());
    if ((!want && !now) || (want && now && std::string(want) == now)) return false;
    if (want) pf_game_strings_set(mod, key.c_str(), want);
    else pf_game_strings_remove(mod, key.c_str());
    return true;
}

}  // namespace pfe::mods
