// The Files workspace's preview (project_tab.h): what the file is, whose copy shows (the project's, else the game's
// own, the vault's original before the game folder's), and the file itself: a picture, a JSON file as a table, text,
// a sound's length.

#include <algorithm>
#include <fstream>

#include "mods/mod_package.h"
#include "mods/project_tab.h"
#include "pudforge/w2r_atlas.h"
#include "pudforge/w2r_media.h"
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

// A PNG or a PCX as the canvas's pixels (premultiplied 0xAABBGGRR). False: not a picture this can read.
bool loadPicture(const fs::path& file, draw::Bitmap& out) {
    std::vector<uint8_t> bytes;
    if (!mods::readWholeFile(file, bytes) || bytes.empty()) return false;
    if (pf_pcx_looks_like(bytes.data(), bytes.size())) {
        char why[128] = "";
        pf_pcx* pcx = pf_pcx_open(bytes.data(), bytes.size(), why, int(sizeof why));
        if (!pcx) return false;
        const int w = pf_pcx_width(pcx), h = pf_pcx_height(pcx);
        out.resize(w, h);
        const bool ok = pf_pcx_to_rgba(pcx, nullptr, out.pixels(), size_t(w) * size_t(h)) >= 0;
        pf_pcx_free(pcx);
        out.opaque = true;
        out.changed();
        return ok;
    }
    pf_w2r_image* img = pf_w2r_image_decode_png(bytes.data(), bytes.size());
    if (!img) return false;
    pf_w2r_image* rgba = pf_w2r_image_channels(img) == 4 ? nullptr : pf_w2r_image_convert(img, 4);
    pf_w2r_image* use = rgba ? rgba : img;
    const int w = pf_w2r_image_width(use), h = pf_w2r_image_height(use);
    const uint8_t* px = pf_w2r_image_pixels(use);
    out.resize(w, h);
    uint32_t* dst = out.pixels();
    for (size_t i = 0, n = size_t(w) * size_t(h); i < n; ++i) {
        const uint32_t a = px[i * 4 + 3];
        const uint32_t r = px[i * 4] * a / 255, g = px[i * 4 + 1] * a / 255, b = px[i * 4 + 2] * a / 255;
        dst[i] = r | (g << 8) | (b << 16) | (a << 24);
    }
    out.changed();
    if (rgba) pf_w2r_image_free(rgba);
    pf_w2r_image_free(img);
    return w > 0 && h > 0;
}

// The picture as large as fits in `box`, its shape kept, never larger than twice its size, in the middle.
void paintFitted(draw::Canvas& c, draw::Bitmap& b, Rect box) {
    if (b.width() <= 0 || b.height() <= 0 || box.empty()) return;
    const double s = std::min({double(box.width()) / b.width(), double(box.height()) / b.height(), 2.0});
    const int w = std::max(1, int(b.width() * s)), h = std::max(1, int(b.height() * s));
    const int x = box.left + (box.width() - w) / 2, y = box.top + (box.height() - h) / 2;
    c.bitmap(b, {0, 0, b.width(), b.height()}, {x, y, x + w, y + h}, s < 1.0);
}

namespace {

std::wstring sizeText(uintmax_t n) {
    if (n < 1024) return format(pfe::tr(L"%d bytes"), int(n));
    if (n < 1024 * 1024) return format(L"%.1f KB", double(n) / 1024.0);
    return format(L"%.1f MB", double(n) / (1024.0 * 1024.0));
}

class FilePreview : public draw::View {
public:
    explicit FilePreview(Document& d) : doc_(d) {
        text_.setMultiline(true);
        text_.setReadOnly(true);
        text_.setFont(draw::FontDesc{draw::Face::Mono, kit::px(12)});
        add(text_, {});
        text_.setVisible(false);
    }

    void show(const std::string& gamePath) {
        path_ = gamePath;
        picture_.resize(0, 0);
        if (table_) remove(*table_), table_.reset();
        text_.setVisible(false);
        note_.clear();
        source_.clear();
        mine_ = false;
        if (!path_.empty()) read();
        place();
        invalidate();
    }

    void paint(draw::Canvas& c) override {
        const kit::Theme& t = kit::theme();
        c.fill({0, 0, width(), height()}, t.panel);
        c.fill({0, 0, 1, height()}, t.border);
        const int pad = kit::px(12);
        if (path_.empty()) {
            c.text({pad, 0, width() - pad, height()}, pfe::tr(L"Select a file to see it here"), t.dim, draw::kCenter | draw::kMiddle);
            return;
        }
        const draw::Font was = c.setFont(c.font(draw::FontDesc{draw::Face::Ui, kit::px(15), true}));
        c.text({pad, pad, width() - pad, pad + kit::px(22)}, widen(utf8Of(pathOf(path_).filename())), t.text, draw::kMiddle | draw::kEllipsis);
        c.setFont(was);
        c.text({pad, pad + kit::px(24), width() - pad, pad + kit::px(42)}, widen(path_), t.dim, draw::kMiddle | draw::kPathEllipsis);
        const std::wstring whose = source_.empty() ? pfe::tr(L"Neither the game nor the project has this file")
                                   : mine_         ? pfe::tr(L"The project's copy")
                                                   : pfe::tr(L"The game's own copy");
        c.text({pad, pad + kit::px(42), width() - pad, pad + kit::px(60)}, whose + (size_.empty() ? L"" : L", " + size_), mine_ ? t.good : t.dim,
               draw::kMiddle | draw::kEllipsis);
        const Rect body = bodyRect();
        if (picture_.width() > 0) {
            paintFitted(c, picture_, {body.left, body.top, body.right, body.bottom - kit::px(24)});
            c.text({body.left, body.bottom - kit::px(20), body.right, body.bottom}, format(L"%d x %d", picture_.width(), picture_.height()), t.dim,
                   draw::kCenter | draw::kMiddle);
        } else if (!note_.empty()) {
            c.text(body, note_, t.dim, draw::kWrap);
        }
    }

    void resized() override { place(); }

private:
    Rect bodyRect() const {
        const int pad = kit::px(12);
        return {pad, pad + kit::px(68), width() - pad, height() - pad};
    }

    void place() {
        const Rect b = bodyRect();
        text_.setFrame(b);
        if (table_) table_->setFrame(b);
    }

    void read() {
        const mods::ModProject& p = doc_.project->project;
        const fs::path root = remasteredRoot();
        source_ = mods::previewSource(p, root.empty() ? fs::path() : mods::gameDataFolder(root), modVault(), path_);
        if (source_.empty()) return;
        fs::path mine;
        std::string why;
        std::error_code ec;
        mine_ = p.resolveContentPath(path_, mine, why) && fs::equivalent(mine, source_, ec);
        const uintmax_t n = fs::file_size(source_, ec);
        size_ = ec ? std::wstring() : sizeText(n);
        const std::string kind = mods::fileKindOf(path_);
        if (kind == "Picture") {
            if (!loadPicture(source_, picture_)) note_ = pfe::tr(L"A picture in a format the preview does not show");
        } else if (kind == "Table") {
            table_ = makeJsonTable(doc_, path_, source_, mine_);
            add(*table_, {});
        } else if (kind == "Text") {
            std::ifstream in(source_, std::ios::binary);
            std::string text, line;
            for (int lines = 0; lines < 400 && std::getline(in, line); ++lines) text += line + "\n";
            text_.setText(widen(text));
            text_.setVisible(true);
        } else if (kind == "Sound") {
            std::vector<uint8_t> head(4096);
            std::ifstream in(source_, std::ios::binary);
            in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
            head.resize(size_t(in.gcount()));
            pf_wav_format f{};
            if (pf_wav_describe(head.data(), head.size(), ec ? -1 : (long long)n, &f))
                note_ = format(pfe::tr(L"A sound: %.1f s, %d Hz, %ls"), pf_wav_duration(&f), f.sample_rate,
                               f.channels > 1 ? pfe::tr(L"stereo") : pfe::tr(L"mono"));
            else note_ = pfe::tr(L"A sound in a format the preview does not describe");
        } else if (kind == "Map") {
            note_ = pfe::tr(L"A map. Open opens it in a map tab of its own.");
        } else if (kind == "Movie") {
            note_ = pfe::tr(L"A movie. Open shows it in the program your computer plays movies with.");
        } else {
            note_ = pfe::tr(L"Game data the preview does not show. Replace puts your own file in the project.");
        }
    }

    Document& doc_;
    std::string path_;
    fs::path source_;
    bool mine_ = false;
    std::wstring size_, note_;
    draw::Bitmap picture_;
    kit::TextField text_;
    std::unique_ptr<draw::View> table_;
};

}  // namespace

std::unique_ptr<draw::View> makeFilePreview(Document& d) { return std::make_unique<FilePreview>(d); }

void showFilePreview(draw::View& preview, const std::string& gamePath) {
    if (auto* p = dynamic_cast<FilePreview*>(&preview)) p->show(gamePath);
}

}  // namespace pfapp
