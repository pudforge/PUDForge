#include "theme.h"

namespace ui::kit {

Theme& theme() {
    static Theme t;
    return t;
}

}  // namespace ui::kit
