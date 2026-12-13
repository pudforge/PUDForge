#pragma once
// A panel that says it is not written yet (pending_*.cpp).

#include "panel.h"
#include "theme.h"

namespace pfapp {

inline std::unique_ptr<Panel> makePlaceholder(std::string id, std::wstring title) {
    class Placeholder : public Panel {
    public:
        Placeholder(std::string id, std::wstring title) : id_(std::move(id)), title_(std::move(title)) {}
        std::string id() const override { return id_; }
        std::wstring title() const override { return title_; }
        void paint(draw::Canvas& c) override {
            c.fill({0, 0, width(), height()}, ui::kit::theme().panel);
            c.text({0, 0, width(), height()}, title_ + L" (not yet ported)", ui::kit::theme().faint, draw::kCenter | draw::kMiddle);
        }

    private:
        std::string id_;
        std::wstring title_;
    };
    return std::make_unique<Placeholder>(std::move(id), std::move(title));
}

}  // namespace pfapp
