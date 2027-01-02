// USB STOP: lets go of the stick, so that it can come out while the unit is on. The start menu keeps its log on the
// stick, so it is asked to move that to RAM first (sp16-bootloader README.md, "What a program gets"): the program
// creates `release_log` in the menu's folder, and the menu syncs the stick and answers with `log_moved`. Then the
// stick is made read-only. The menu ends the program when the stick is pulled. USB STOP again takes the stick back.
//
// A menu that cannot move its log lets go of the stick on POWER only, and the note says so. UI thread. Nothing here
// waits: step() runs once a frame.
#pragma once

#include "base/Result.h"

#include <functional>
#include <string>

namespace app
{
class StickRelease
{
public:
    static constexpr const char* kMenuFolder = "/tmp/bootmenu";
    static constexpr double kAgainMs = 5000; // a second press within it lets go with the session not saved
    static constexpr double kGiveUpMs = 5000;

    struct Stick
    {
        std::function<base::Result<void>()> writeWhatWaits; // settings and the like, each write checked
        std::function<void(bool)> logToStick;               // the program's own log file
        std::function<base::Result<void>(bool)> setWritable;
    };
    // What the program does with the stick now
    struct Use
    {
        bool writing = false;   // a session or a WAV
        bool recording = false; // a take or an arrangement, which would be left unsaved
        bool unsaved = false;
    };

    // `menuFolder`: where the start menu keeps its session. Without its `runner.caps` only POWER lets go.
    StickRelease(const std::string& menuFolder, Stick stick);

    // Each returns what to say on the screen, empty for nothing.
    std::string press(Use use, double nowMs);
    std::string step(Use use, double nowMs);
    // The program is about to write on its own account, for POWER or a quit: the stick is taken back without a word.
    void takeBack();

    bool released() const noexcept { return state_ == State::Released; }
    bool letsGo() const noexcept { return state_ == State::LettingGo; }

private:
    enum class State
    {
        InUse,
        LettingGo,
        Released,
    };

    std::string ask_, answer_;
    Stick stick_;
    bool offered_ = false;
    bool unsavedAgreed_ = false; // the second press let the session go
    State state_ = State::InUse;
    double askedMs_ = 0, unsavedMs_ = -kAgainMs;
};
} // namespace app
