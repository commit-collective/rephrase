// The settings page's list (app/SettingsList.h): stepping values and rewriting rephrase.conf.
#include "app/SettingsList.h"
#include "app/TakeName.h"

#include <cstdio>
#include <string>

namespace
{
int failures = 0;
#define CHECK(x)                                                    \
    do                                                              \
    {                                                               \
        if (! (x))                                                  \
        {                                                           \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++failures;                                             \
        }                                                           \
    } while (0)

void steps()
{
    const auto* range = app::findSetting("pitch_range");
    CHECK(range != nullptr && range->min == 1 && range->max == 24);
    CHECK(app::stepSetting(*range, "12", 3) == "15");
    CHECK(app::stepSetting(*range, "23", 5) == "24"); // stops at its ends
    CHECK(app::stepSetting(*range, "", -1) == "11");  // none set: from the fallback
    const auto* out2 = app::findSetting("output2");
    CHECK(out2 != nullptr && out2->atStart);
    CHECK(app::stepSetting(*out2, "master", 1) == "thru" && app::stepSetting(*out2, "keep", 1) == "keep");
    CHECK(app::settingText(*out2, "thru") == "THRU");
    const auto* name = app::findSetting("take_name");
    CHECK(name->fallback == app::kDefaultTakeName && name->choices.front() == app::kDefaultTakeName);
    CHECK(app::stepSetting(*name, "my own {n}", 1) == name->choices.front()); // a value of the file's own
    CHECK(app::settingText(*app::findSetting("midi_map"), "/media/x/maps/dj.txt") == "dj.txt");
    CHECK(app::findSetting("nothing") == nullptr);
    for (const auto& d : app::settingDefs()) // every setting says what it does
        CHECK(d.description != nullptr && d.description[0] != '\0');
}

void configLines()
{
    using app::setConfigLine;
    CHECK(setConfigLine("", "a", "1") == "a=1\n");
    CHECK(setConfigLine("# mine\nb=2\n", "a", "1") == "# mine\nb=2\na=1\n");
    CHECK(setConfigLine("b=2", "a", "1") == "b=2\na=1\n");
    CHECK(setConfigLine("a=0\n# a=5\nenv=X=1\n", "a", "1") == "a=1\n# a=5\nenv=X=1\n");
    CHECK(setConfigLine(" a = 0\r\nb=2\n", "a", "7") == "a=7\nb=2\n");
    CHECK(setConfigLine("ab=1\n", "a", "2") == "ab=1\na=2\n");
}
// The list alone says what a setting is when the file says nothing or something it does not take
void values()
{
    std::map<std::string, std::string> s {{"pitch_range", "99"}, {"timeline_back", "x"}, {"tempo_match", "fast"},
                                          {"take_name", "{n}"}};
    CHECK(app::settingOf(s, "pitch_range") == "24");
    CHECK(app::settingOf(s, "timeline_back") == "4");
    CHECK(app::settingOf(s, "timeline_ahead") == "4");
    CHECK(app::settingOf(s, "tempo_match") == "normal");
    CHECK(app::settingOf(s, "take_name") == "{n}");
    CHECK(app::settingOf({}, "take_name") == app::kDefaultTakeName);
    CHECK(app::settingOf({}, "log_file") == "0");
    CHECK(app::settingOf(s, "unknown").empty());
    CHECK(app::settingsHelp().find("  pitch_range=1..24") != std::string::npos);
}
} // namespace

int main()
{
    steps();
    configLines();
    values();
    if (failures == 0)
        std::printf("settings list: all passed\n");
    return failures == 0 ? 0 : 1;
}
