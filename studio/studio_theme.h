#pragma once
#include <xn/theme.hpp>

namespace studio {
inline xn::ui::Theme studioTheme() {
    xn::ui::Theme theme;
    theme.mode=xn::ui::ThemeMode::dark;
    theme.dark.accent=0x70b5ea;
    return theme;
}
}
