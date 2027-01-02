// Host tests of the text cut to fit (scripts/host-tests.sh), each character 10 wide
#include "gui/core/FitText.h"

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
    } while (false)

constexpr auto kStyle = gui::TextStyleId::Label;
const gui::TextMeasure measure = [](gui::TextStyleId, std::string_view t)
{
    int n = 0;
    for (const char c : t)
        n += (static_cast<unsigned char>(c) & 0xC0) != 0x80 ? 10 : 0;
    return static_cast<float>(n);
};

void cut()
{
    CHECK(gui::fitted(measure, kStyle, "Faded", 50) == "Faded");
    CHECK(gui::fitted(measure, kStyle, "Faded Again", 80) == "Faded...");
    CHECK(gui::fitted(measure, kStyle, "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 40) == "\xC3\xA9...");
    CHECK(gui::fitted(measure, kStyle, "Faded", 10) == "...");
    CHECK(gui::fittedEnd(measure, kStyle, "Faded", 50) == "Faded");
    CHECK(gui::fittedEnd(measure, kStyle, "Faded Again", 50) == "Again");
    CHECK(gui::fittedEnd(measure, kStyle, "a\xC3\xA9\xC3\xA9", 10) == "\xC3\xA9");
    CHECK(gui::fittedEnd(measure, kStyle, "Faded", 5).empty());
}

// Two takes of one long title still differ
void names()
{
    CHECK(gui::fittedName(measure, kStyle, "Faded 125 5", 110) == "Faded 125 5");
    CHECK(gui::fittedName(measure, kStyle, "Unspoken Thoughts 125 5", 140) == "Unspo... 125 5");
    CHECK(gui::fittedName(measure, kStyle, "Unspoken Thoughts 125 12", 60) == "... 12"); // no room for the tempo too
    CHECK(gui::fittedName(measure, kStyle, "Unspoken Thoughts", 100) == "Unspoke...");
    CHECK(gui::fittedName(measure, kStyle, "1999 2000 2001", 120) == "1... 2000 2001" ||
          gui::fittedName(measure, kStyle, "1999 2000 2001", 120) == "1999... 2001");
    CHECK(gui::fittedName(measure, kStyle, "12345678901234567890", 100) == "1234567...");
}

// From its start to its end, held at each, then again
void scrolls()
{
    const auto at = [](double ms) { return gui::scrolled(measure, kStyle, "Faded Again", 50, ms); };
    CHECK(gui::scrolled(measure, kStyle, "Faded", 50, 5000) == "Faded");
    CHECK(at(-10) == "Faded" && at(0) == "Faded" && at(1500) == "Faded");
    CHECK(at(1500 + 185) == "aded ");
    CHECK(at(1500 + 6 * 180 + 5) == "Again" && at(2 * 1500 + 6 * 180 - 5) == "Again");
    CHECK(at(2 * 1500 + 6 * 180 + 5) == "Faded");
    CHECK(gui::scrolled(measure, kStyle, "\xC3\xA9\xC3\xA8", 10, 1500 + 185) == "\xC3\xA8");
}
} // namespace

int main()
{
    cut();
    names();
    scrolls();
    if (failures == 0)
        std::printf("fit_text_test: ok\n");
    return failures == 0 ? 0 : 1;
}
