// USB STOP with a start menu that moves its log, with one that does not, and with a stick that stays busy
// (app/StickRelease.h)
#include "app/StickRelease.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

static int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL line %d: %s\n", __LINE__, #x);                                                           \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

namespace
{
const std::string kFolder = "/tmp/rephrase-stick-test-" + std::to_string(::getpid());

struct FakeStick
{
    bool writable = true, log = true, busy = false, full = false;
    int writes = 0;

    app::StickRelease::Stick calls()
    {
        using R = base::Result<void>;
        return {[this]
                {
                    CHECK(writable);
                    ++writes;
                    return full ? R::failure("Settings not saved", "full") : R{};
                },
                [this](bool on) { log = on; },
                [this](bool on)
                {
                    if (! on && (busy || log))
                        return R::failure("The stick is busy", "busy");
                    writable = on;
                    return R{};
                }};
    }
};

void touch(const char* name, const char* text = "")
{
    std::ofstream(kFolder + "/" + name) << text;
}

void freshMenu(bool movesLog)
{
    std::filesystem::remove_all(kFolder);
    std::filesystem::create_directories(kFolder);
    if (movesLog)
        touch("runner.caps", "release-log\n");
}

bool asked()
{
    return std::filesystem::exists(kFolder + "/release_log");
}

void olderMenu()
{
    freshMenu(false);
    FakeStick stick;
    app::StickRelease usb(kFolder, stick.calls());
    CHECK(usb.press({}, 0) == "PRESS POWER, THEN TAKE THE STICK OUT");
    CHECK(usb.press({false, false, true}, 0) == "SAVE THE SESSION, THEN PRESS POWER");
    CHECK(! asked() && ! usb.letsGo() && stick.writable && stick.log);
}

void letsGoAndTakesBack()
{
    freshMenu(true);
    FakeStick stick;
    app::StickRelease usb(kFolder, stick.calls());
    CHECK(usb.press({true}, 0) == "WAIT, THE STICK IS BEING WRITTEN" && ! asked());
    CHECK(usb.press({}, 0).empty() && asked() && usb.letsGo() && ! stick.log);
    CHECK(usb.step({}, 100).empty() && stick.writable); // no answer yet
    touch("log_moved");
    CHECK(usb.step({true}, 200).empty() && stick.writable); // a save began in between
    stick.busy = true;
    CHECK(usb.step({}, 300).empty() && ! usb.released());
    stick.busy = false;
    CHECK(usb.step({}, 400) == "YOU CAN TAKE THE STICK OUT");
    CHECK(usb.released() && ! stick.writable && stick.writes == 3);
    CHECK(usb.step({}, 500).empty());
    CHECK(usb.press({}, 600) == "THE STICK IS IN USE AGAIN" && stick.writable && stick.log && ! usb.released());
    // The menu's log stays in RAM, so the next time is quick
    CHECK(usb.press({}, 700).empty() && usb.step({}, 701) == "YOU CAN TAKE THE STICK OUT");
    usb.takeBack();
    CHECK(stick.writable && stick.log && ! usb.released());
}

void unsavedSession()
{
    freshMenu(true);
    FakeStick stick;
    app::StickRelease usb(kFolder, stick.calls());
    const app::StickRelease::Use unsaved{false, false, true};
    CHECK(! usb.press(unsaved, 1000).empty() && ! usb.letsGo());
    CHECK(! usb.press(unsaved, 7000).empty() && ! usb.letsGo()); // too late to count as the second
    CHECK(usb.press(unsaved, 8000).empty() && usb.letsGo());
}

void recording()
{
    freshMenu(true);
    FakeStick stick;
    app::StickRelease usb(kFolder, stick.calls());
    const app::StickRelease::Use records{false, true}, unsaved{false, false, true};
    CHECK(! usb.press(records, 0).empty() && ! usb.letsGo() && ! asked());
    // One that begins before the start menu answers, and a take that came since
    for (const auto& since : {records, unsaved})
    {
        CHECK(usb.press({}, 1000).empty() && usb.letsGo());
        touch("log_moved");
        CHECK(! usb.step(since, 1100).empty() && ! usb.letsGo() && ! usb.released() && stick.writable && stick.log);
    }
    CHECK(usb.press(unsaved, 1200).empty() && usb.step(unsaved, 1300) == "YOU CAN TAKE THE STICK OUT");
}

void givesUp()
{
    freshMenu(true);
    FakeStick stick;
    app::StickRelease usb(kFolder, stick.calls());
    CHECK(usb.press({}, 0).empty());
    CHECK(usb.step({}, 4999).empty());
    CHECK(! usb.step({}, 5000).empty() && ! usb.released() && ! usb.letsGo() && stick.log && stick.writable);
    stick.full = true;
    CHECK(usb.press({}, 6000) == "SETTINGS NOT SAVED" && ! usb.letsGo() && stick.log);
}
} // namespace

int main()
{
    olderMenu();
    letsGoAndTakesBack();
    unsavedSession();
    recording();
    givesUp();
    std::filesystem::remove_all(kFolder);
    std::printf(failures == 0 ? "stick_release_test: ok\n" : "stick_release_test: %d failures\n", failures);
    return failures != 0;
}
