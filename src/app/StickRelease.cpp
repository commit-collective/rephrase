// USB STOP (see StickRelease.h).
#include "app/StickRelease.h"

#include "base/Log.h"

#include <filesystem>
#include <fstream>
#include <utility>

namespace app
{
namespace
{
bool movesItsLog(const std::string& menuFolder)
{
    std::ifstream in(menuFolder + "/runner.caps");
    for (std::string word; in >> word;)
        if (word == "release-log")
            return true;
    return false;
}

constexpr const char* kRecordingNote = "WAIT UNTIL THE RECORDING ENDS";
constexpr const char* kUnsavedNote = "NOT SAVED. USB STOP AGAIN TO GO ON";
} // namespace

StickRelease::StickRelease(const std::string& menuFolder, Stick stick)
    : ask_(menuFolder + "/release_log"), answer_(menuFolder + "/log_moved"), stick_(std::move(stick)),
      offered_(movesItsLog(menuFolder))
{
}

std::string StickRelease::press(Use use, double nowMs)
{
    if (state_ == State::LettingGo)
        return {};
    if (state_ == State::Released)
    {
        takeBack();
        return released() ? "THE STICK STAYS READ-ONLY" : "THE STICK IS IN USE AGAIN";
    }
    if (use.writing)
        return "WAIT, THE STICK IS BEING WRITTEN";
    if (use.recording)
        return kRecordingNote;
    if (! offered_)
        return use.unsaved ? "SAVE THE SESSION, THEN PRESS POWER" : "PRESS POWER, THEN TAKE THE STICK OUT";
    if (use.unsaved && nowMs - unsavedMs_ >= kAgainMs)
    {
        unsavedMs_ = nowMs;
        return kUnsavedNote;
    }
    unsavedMs_ = -kAgainMs;
    unsavedAgreed_ = use.unsaved;
    if (const auto r = stick_.writeWhatWaits(); ! r)
    {
        APP_LOG_WARN("app", "USB STOP refused: %s (%s)", r.error().message.c_str(), r.error().detail.c_str());
        return "SETTINGS NOT SAVED";
    }
    APP_LOG_INFO("app", "USB STOP: letting go of the stick");
    stick_.logToStick(false);
    const std::ofstream ask{ask_}; // an empty file: its existence is the message
    askedMs_ = nowMs;
    state_ = State::LettingGo;
    return {};
}

std::string StickRelease::step(Use use, double nowMs)
{
    if (state_ != State::LettingGo)
        return {};
    if (use.recording || (use.unsaved && ! unsavedAgreed_)) // since then
    {
        takeBack();
        if (use.recording)
            return kRecordingNote;
        unsavedMs_ = nowMs;
        return kUnsavedNote;
    }
    if (use.writing) // a save that began since then ends first
    {
        askedMs_ = nowMs;
        return {};
    }
    std::string why = "the start menu did not answer";
    if (std::error_code ec; std::filesystem::exists(answer_, ec))
    {
        auto r = stick_.writeWhatWaits();
        if (r)
            r = stick_.setWritable(false); // refused while a file is open for writing, so it is tried again
        if (r)
        {
            state_ = State::Released;
            APP_LOG_INFO("app", "USB STOP: the stick can come out");
            return "YOU CAN TAKE THE STICK OUT";
        }
        why = r.error().detail;
    }
    if (nowMs - askedMs_ < kGiveUpMs)
        return {};
    state_ = State::InUse;
    stick_.logToStick(true);
    APP_LOG_WARN("app", "USB STOP: the stick is still in use (%s)", why.c_str());
    return "STILL IN USE. PRESS POWER INSTEAD";
}

void StickRelease::takeBack()
{
    if (state_ == State::InUse)
        return;
    if (state_ == State::Released)
        if (const auto r = stick_.setWritable(true); ! r)
        {
            APP_LOG_WARN("app", "USB STOP: the stick stays read-only (%s)", r.error().detail.c_str());
            return;
        }
    state_ = State::InUse;
    stick_.logToStick(true);
    APP_LOG_INFO("app", "USB STOP: the stick is in use again");
}
} // namespace app
