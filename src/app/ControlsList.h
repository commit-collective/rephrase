// The pages and the shortcuts that CONTROLS lists in the settings (gui/screens/settings/ControlsView.h). The views come
// first, in their order. A key that changes in the app changes here too.
#pragma once

#include "app/Pages.h"
#include "gui/screens/settings/ControlsView.h"

#include <array>

namespace app
{
inline constexpr std::array<gui::settings::PageLink, 13> kPageLinks{{
    {"View A", "BAR 1"},
    {"View B", "BAR 2"},
    {"View C", "BAR 3"},
    {"View D", "BAR 4"},
    {"Sampling", "SAMPLING"},
    {"Slice", "SLICE"},
    {"Regroove", "HOT SLICE"},
    {"Stems", "SCALE"},
    {"FX", "FX"},
    {"Snapshots", "TAP IN B"},
    {"Arranger", "PATTERN"},
    {"Project", "PROJECT"},
    {"Settings", "HOLD HOME"},
}};
// Where each of them goes. The navigator puts a page over the layout there is.
inline constexpr std::array<Page, kPageLinks.size()> kPageTargets{{
    {PageKind::Layout, 0, false},
    {PageKind::Layout, 1, false},
    {PageKind::Layout, 2, false},
    {PageKind::Layout, 3, false},
    {PageKind::Layout, 0, true},
    {PageKind::Slice},
    {PageKind::Groove},
    {PageKind::Stems},
    {PageKind::Fx},
    {PageKind::SnapshotTable},
    {PageKind::Arranger},
    {PageKind::Project},
    {PageKind::Settings},
}};

namespace shortcut_group
{
inline constexpr const char *kPages = "PAGES", *kTakes = "TAKES", *kRecording = "RECORDING", *kSnapshots = "SNAPSHOTS",
                            *kMix = "MIX", *kMode = "HOT SLICE AND STEMS", *kClock = "OWN CLOCK", *kLeave = "LEAVING";
}
inline constexpr std::array<gui::settings::Shortcut, 22> kShortcuts{{
    {shortcut_group::kPages, {"SHIFT", "+", "HOME"}, "Start page"},
    {shortcut_group::kTakes, {"SHIFT", "+", "PAD"}, "Select without playing"},
    {shortcut_group::kTakes, {"SHIFT", "+", "PAD", "then", "FREE PAD"}, "Copy the take"},
    {shortcut_group::kTakes, {"SHIFT", "+", "HOLD PAD 1 S"}, "Delete the take"},
    {shortcut_group::kRecording, {"REC"}, "Next bars, on a free pad"},
    {shortcut_group::kRecording, {"SHIFT", "+", "REC"}, "Last bars, on a free pad"},
    {shortcut_group::kRecording, {"REC", "+", "PAD"}, "Next bars, on that pad"},
    {shortcut_group::kRecording, {"SHIFT", "+", "REC", "+", "PAD"}, "Last bars, on that pad"},
    {shortcut_group::kRecording, {"SHIFT", "+", "SAMPLING"}, "Hear the input in the headphones"},
    {shortcut_group::kSnapshots, {"SHIFT", "+", "STEP KEY"}, "Store over it"},
    {shortcut_group::kSnapshots, {"SHIFT", "+", "HOLD STEP KEY 1 S"}, "Delete it"},
    {shortcut_group::kSnapshots, {"SHIFT", "+", "BAR 1 TO 4"}, "Snapshots 1-16 to 49-64"},
    {shortcut_group::kMix, {"STRIP HOLD"}, "Collect changes, land them at once"},
    {shortcut_group::kMix, {"SHIFT", "+", "SCENE"}, "Drop the changes made in CUE"},
    {shortcut_group::kMix, {"SHIFT", "+", "FX"}, "Next effect"},
    {shortcut_group::kMix, {"SHIFT", "+", "HOT SLICE"}, "New variation"},
    {shortcut_group::kMix, {"SHIFT", "+", "PATTERN"}, "Play the arrangement"},
    {shortcut_group::kMode, {"MODE"}, "Random variation or stem mix"},
    {shortcut_group::kMode, {"SHIFT", "+", "MODE"}, "Back to the one before"},
    {shortcut_group::kClock, {"SHIFT", "+", "NUDGE"}, "Bend the beat while held"},
    {shortcut_group::kLeave, {"SHIFT", "+", "BACK"}, "Boot menu"},
    {shortcut_group::kLeave, {"POWER"}, "Standby"},
}};
} // namespace app
