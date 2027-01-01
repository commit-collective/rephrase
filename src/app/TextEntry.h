// A line of text typed on the on-screen keyboard (gui/screens/keyboard), by touch or with the browse knob and its
// push. The first letter is a capital, CAPS turns capitals on and off, and SHIFT held gives one too. Plain code, tested
// on the host (tests/text_entry_test.cpp).
#pragma once

#include "gui/screens/keyboard/KeyboardLayout.h"
#include "gui/screens/keyboard/KeyboardView.h"

#include <cstddef>
#include <string>
#include <utility>

namespace app
{
class TextEntry
{
public:
    static constexpr std::size_t kLongest = 40; // bytes: what the text's box has room for
    enum class Outcome
    {
        Typing,
        Done,
        Cancelled,
    };

    explicit TextEntry(std::string text = {}) : text_(std::move(text)) {}

    const std::string& text() const noexcept { return text_; }
    int focus() const noexcept { return focus_; }
    // What a letter types as now, `shift` whether SHIFT is held
    bool capitals(bool shift) const noexcept { return shift || caps_ || (first_ && text_.empty()); }

    // The keyboard with it, `placeholder` while there is no text
    gui::keyboard::KeyboardView view(std::string title, std::string placeholder, bool shift) const
    {
        return {std::move(title), text_, std::move(placeholder), focus_, capitals(shift)};
    }

    // The browse knob: through the keys, round the ends
    void turn(int steps) noexcept
    {
        constexpr int n = gui::keyboard::kKeys;
        focus_ = ((focus_ + steps) % n + n) % n;
    }
    // Its push: the key in focus
    Outcome push(bool shift) { return press(focus_, shift); }
    // A touch on a key, which takes the focus
    Outcome press(int key, bool shift)
    {
        using gui::keyboard::KeyKind;
        focus_ = key;
        const auto k = gui::keyboard::keyOf(key);
        switch (k.kind)
        {
        case KeyKind::Character:
            type(capitals(shift) ? k.character : lower(k.character));
            break;
        case KeyKind::Space:
            if (! text_.empty())
                type(' ');
            break;
        case KeyKind::Caps:
            caps_ = ! capitals(false);
            first_ = false;
            break;
        case KeyKind::Delete:
            deleteLast();
            break;
        case KeyKind::Clear:
            text_.clear();
            first_ = true;
            break;
        case KeyKind::Cancel:
            return Outcome::Cancelled;
        case KeyKind::Done:
            while (! text_.empty() && text_.back() == ' ')
                text_.pop_back();
            return Outcome::Done;
        }
        return Outcome::Typing;
    }

private:
    static char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
    void type(char c)
    {
        if (text_.size() < kLongest)
            text_ += c;
    }
    // A whole character, however many bytes it takes
    void deleteLast()
    {
        while (! text_.empty())
        {
            const auto c = static_cast<unsigned char>(text_.back());
            text_.pop_back();
            if ((c & 0xC0) != 0x80)
                break;
        }
        first_ = first_ || text_.empty();
    }

    std::string text_;
    int focus_ = gui::keyboard::kFirstLetter;
    bool caps_ = false, first_ = true; // first_: a capital begins the text
};
} // namespace app
