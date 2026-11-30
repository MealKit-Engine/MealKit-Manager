#pragma once

// The Manager's names for the suite tokens (MkKit) and its font scope helper.
// The Manager is an "occasional screen": icon + label buttons, one accent (primary) button per page.
#include <mkkit/Style.h>

#include <imgui.h>

namespace mkmanager::theme {

// The values are MkKit's (mkkit/Tokens.h, mkkit/Style.h); these names are the Manager's way to them
using mkkit::accent;
using mkkit::accentDown;
using mkkit::accentHover;
using mkkit::danger;
using mkkit::focus;
using mkkit::good;
using mkkit::gray;
using mkkit::rgb;
using mkkit::warning;
using mkkit::tokens::kBody;
using mkkit::tokens::kBodyLarge;
using mkkit::tokens::kCaption;
using mkkit::tokens::kCardRounding;
using mkkit::tokens::kFieldRounding;
using mkkit::tokens::kPillRounding;
using mkkit::tokens::kSubtitle;
using mkkit::tokens::kTitle;

// Fonts loaded by main.cpp loadFonts (semibold falls back to regular)
struct Fonts {
    ImFont* regular = nullptr;
    ImFont* semibold = nullptr;
};
inline Fonts& fonts() {
    static Fonts f;
    return f;
}

// Scoped font + size: theme::FontScope title(theme::kTitle, true);
struct FontScope {
    FontScope(float size, bool strong = false) { ImGui::PushFont(strong && fonts().semibold ? fonts().semibold : fonts().regular, size); }
    ~FontScope() { ImGui::PopFont(); }
    FontScope(const FontScope&) = delete;
    FontScope& operator=(const FontScope&) = delete;
};

} // namespace mkmanager::theme
