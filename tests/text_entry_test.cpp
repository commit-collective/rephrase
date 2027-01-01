// Host tests of the on-screen keyboard's typing and its keys (scripts/host-tests.sh)
#include "app/TextEntry.h"

#include <cstdio>
#include <string_view>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

using app::TextEntry;
using Outcome = TextEntry::Outcome;
namespace kb = gui::keyboard;

int keyNamed(std::string_view label)
{
    for (int i = 0; i < kb::kKeys; ++i)
        if (kb::keyOf(i).label == label)
            return i;
    return -1;
}

void type(TextEntry& t, std::string_view labels)
{
    for (std::size_t i = 0; i < labels.size(); ++i)
        CHECK(t.press(labels[i] == ' ' ? keyNamed("SPACE") : keyNamed(labels.substr(i, 1)), false) == Outcome::Typing);
}

// The first letter is a capital, the others only with CAPS or SHIFT, and spaces do not stand at the ends
void typing()
{
    TextEntry t;
    CHECK(t.capitals(false));
    type(t, " FRIDAY 2 ");
    CHECK(t.text() == "Friday 2 ");
    CHECK(! t.capitals(false) && t.capitals(true));
    (void)t.press(keyNamed("A"), true);
    CHECK(t.text() == "Friday 2 A");
    (void)t.press(keyNamed("CAPS"), false);
    type(t, "BC");
    (void)t.press(keyNamed("CAPS"), false);
    type(t, "D ");
    CHECK(t.press(keyNamed("DONE"), false) == Outcome::Done);
    CHECK(t.text() == "Friday 2 ABCd");
    CHECK(t.press(keyNamed("CANCEL"), false) == Outcome::Cancelled);

    TextEntry small; // CAPS turns the first capital off
    (void)small.press(keyNamed("CAPS"), false);
    type(small, "AB");
    CHECK(small.text() == "ab");
    TextEntry full;
    for (int i = 0; i < 60; ++i)
        type(full, "X");
    CHECK(full.text().size() == TextEntry::kLongest);
}

// DELETE takes a whole character, CLEAR all of them, and an emptied text begins with a capital again
void deleting()
{
    TextEntry t("Caf\xC3\xA9");
    (void)t.press(keyNamed("DELETE"), false);
    CHECK(t.text() == "Caf");
    (void)t.press(keyNamed("CLEAR"), false);
    CHECK(t.text().empty() && t.capitals(false));
    (void)t.press(keyNamed("DELETE"), false);
    type(t, "OK");
    CHECK(t.text() == "Ok");
}

// The knob goes round both ends, and a push types the key it stands on
void knob()
{
    TextEntry t;
    CHECK(kb::keyOf(t.focus()).character == 'Q');
    t.turn(1);
    CHECK(t.push(false) == Outcome::Typing && t.text() == "W");
    t.turn(-kb::kFirstLetter - 2);
    CHECK(kb::keyOf(t.focus()).kind == kb::KeyKind::Done);
    CHECK(t.push(false) == Outcome::Done);
}

// What the keyboard shows
void shown()
{
    TextEntry t("Warm");
    const auto v = t.view("TITLE", "NONE", false);
    CHECK(v.title == "TITLE" && v.text == "Warm" && v.placeholder == "NONE" && v.focus == t.focus() && ! v.capitals);
    CHECK(t.view({}, {}, true).capitals);
}

// Each key is found at its middle, and the keys leave no gap between them
void places()
{
    for (int i = 0; i < kb::kKeys; ++i)
    {
        const auto c = kb::keyCell(i);
        CHECK(kb::keyAt(static_cast<int>(c.x + c.w / 2), static_cast<int>(c.y + c.h / 2)) == i);
    }
    for (int x = 40; x < 760; ++x)
        CHECK(kb::keyAt(x, 200) >= 0 && kb::keyAt(x, 400) >= 0);
    CHECK(kb::keyAt(400, 90) == -1 && kb::keyAt(400, 450) == -1);
}
} // namespace

int main()
{
    typing();
    deleting();
    knob();
    places();
    shown();
    if (failures == 0)
        std::printf("text_entry_test: ok\n");
    return failures == 0 ? 0 : 1;
}
