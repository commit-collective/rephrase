// The takes' names from a template (app/TakeName.h).
#include "app/TakeName.h"

#include <cstdio>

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
    } while (0)

void names()
{
    app::TakeFields f;
    f.title = "Some Track";
    f.bpm = 127.6;
    f.beats = 4;
    f.n = 3;
    f.deck = 2;
    f.id = 875;
    f.drive = 1;
    CHECK(app::takeName(app::kDefaultTakeName, f) == "Some Track 128 3");
    CHECK(app::takeName("{deck}-{id}@{drive} {len}", f) == "2-875@1 4beat");
    CHECK(app::takeName("kick {bpm} take {n}", f) == "kick 128 take 3");
    // Unknown fields and a lone brace stay
    CHECK(app::takeName("{what} {title", f) == "{what} {title");
    // No title: "take"
    f.title = "";
    CHECK(app::takeName("{title} {n}", f) == "take 3");
    // What a file name cannot have becomes -
    f.title = "AC/DC: Live? \"Yes\" <1|2> \\";
    CHECK(app::takeName("{title}", f) == "AC-DC- Live- -Yes- -1-2- -");
    // Cut on a character, never inside one
    std::string long_;
    for (int i = 0; i < 40; ++i)
        long_ += "\xC3\xA9";
    f.title = long_;
    const auto cut = app::takeName("{title} {title}", f);
    CHECK(cut.size() == 95); // 96 would split the 8th character after the space
}
} // namespace

// A take is named from its source as kept when its cut began, not from what the input follows when it is whole
void keptSource()
{
    const app::TakeSource kept{"First Track", 124, 1, 2, 77}; // when the cut began
    auto f = app::takeFields(kept, 0, 8, 5);
    CHECK(app::takeName("{title} {bpm} {deck}-{id}@{drive} {len} {n}", f) == "First Track 124 1-77@2 8beat 5");
    f = app::takeFields({"", 124, 1, 2, 77}, 126.4, 4, 6); // its own tempo wins, no title
    CHECK(f.bpm == 126.4 && f.title.empty() && f.beats == 4 && f.n == 6);
}

// The title alone, for where the numbers have no room
void titles()
{
    CHECK(app::titleOf("Some Track 128 3", app::kDefaultTakeName) == "Some Track");
    CHECK(app::titleOf("Track 1999 128 3", app::kDefaultTakeName) == "Track 1999");
    CHECK(app::titleOf("Track 1999", "{title}") == "Track 1999");
    CHECK(app::titleOf("128 3", "{bpm} {n}") == "128 3");
    CHECK(app::titleOf("MY DROP", app::kDefaultTakeName) == "MY DROP"); // renamed
    CHECK(app::titleOf("", app::kDefaultTakeName).empty());
}

int main()
{
    names();
    titles();
    keptSource();
    if (failures == 0)
        std::printf("take names: all passed\n");
    return failures == 0 ? 0 : 1;
}
