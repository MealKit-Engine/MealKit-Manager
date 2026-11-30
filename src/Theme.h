#pragma once

// The Manager's names for the suite tokens, colors and font scope (MkKit).
// The Manager is an "occasional screen": icon + label buttons, one accent (primary) button per page.
#include <mkkit/Fonts.h>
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

// theme::FontScope title(theme::kTitle, true);
using mkkit::FontScope;

} // namespace mkmanager::theme
