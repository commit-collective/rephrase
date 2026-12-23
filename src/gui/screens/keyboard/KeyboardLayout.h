// The on-screen keyboard's keys and where they stand: KeyboardScreen draws them there, a touch is looked up there,
// and the browse knob goes through them in this order.
#pragma once

#include "gui/screens/home/HomeLayout.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace gui::keyboard
{
enum class KeyKind
{
    Character,
    Caps,
    Space,
    Delete,
    Clear,
    Cancel,
    Done,
};

struct Key
{
    KeyKind kind = KeyKind::Character;
    char character = 0; // a letter as a capital
    std::string_view label{};
};

inline constexpr std::string_view kCharacters = "1234567890"
                                                "QWERTYUIOP"
                                                "ASDFGHJKL'"
                                                "ZXCVBNM-&.";
inline constexpr std::array<Key, 6> kActionKeys{{{KeyKind::Caps, 0, "CAPS"},
                                                 {KeyKind::Space, ' ', "SPACE"},
                                                 {KeyKind::Delete, 0, "DELETE"},
                                                 {KeyKind::Clear, 0, "CLEAR"},
                                                 {KeyKind::Cancel, 0, "CANCEL"},
                                                 {KeyKind::Done, 0, "DONE"}}};
inline constexpr int kPerRow = 10;
inline constexpr int kCharacterKeys = static_cast<int>(kCharacters.size());
inline constexpr int kKeys = kCharacterKeys + static_cast<int>(kActionKeys.size());
inline constexpr int kFirstLetter = kPerRow; // Q

inline constexpr float kKeysLeft = 40, kKeysTop = 134, kKeysW = 720, kRowPitch = 60, kKeyGap = 6;
inline constexpr home::Box kTextBox{40, 64, 720, 56};

constexpr Key keyOf(int key) noexcept
{
    if (key < kCharacterKeys)
        return {KeyKind::Character, kCharacters[static_cast<std::size_t>(key)],
                kCharacters.substr(static_cast<std::size_t>(key), 1)};
    return kActionKeys[static_cast<std::size_t>(key - kCharacterKeys)];
}

// A key's place, the gap around it with it: no touch falls between two keys
constexpr home::Box keyCell(int key) noexcept
{
    const bool action = key >= kCharacterKeys;
    const float w = kKeysW / static_cast<float>(action ? kActionKeys.size() : std::size_t{kPerRow});
    const int row = key / kPerRow, column = action ? key - kCharacterKeys : key % kPerRow;
    return {kKeysLeft + static_cast<float>(column) * w, kKeysTop + static_cast<float>(row) * kRowPitch, w, kRowPitch};
}

// The key at a touch, -1 for none
inline int keyAt(int x, int y) noexcept
{
    for (int i = 0; i < kKeys; ++i)
        if (keyCell(i).holds(x, y))
            return i;
    return -1;
}
} // namespace gui::keyboard
