// The session's undo history: the pads' takes as each edit left them. An edit is a take recorded, re-recorded or
// deleted, or a knob turned. Playing them (launch, stop, cue, the transport) is never a step.
//
// A step holds the takes by reference to their assets in the pool, never their audio: each session the history
// keeps holds one reference to each of its assets. When memory runs short, the oldest steps go first.
//
// Plain code for the UI thread, tested on the host (tests/history_test.cpp).
#pragma once

#include "app/AudioPool.h"
#include "app/TakeName.h"
#include "engine/Takes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

namespace app
{
// The steps kept back. Their audio is the real limit, and the oldest go first when it runs short.
inline constexpr std::size_t kHistorySteps = 100;

// A pad's take as the session keeps it: what brings it back as it was
struct PadTake
{
    AudioPool::Handle asset; // none: the pad is empty
    std::uint32_t id = 0;
    int cutBeats = 0;
    double cutFramesPerBeat = 0;
    engine::TakeControls controls{};
    int countBeats = 0; // the beats the knobs were set in, 0 for its cut beats
    std::string name;
    TakeSource source;
    bool empty() const noexcept { return ! asset.valid(); }
    bool operator==(const PadTake& o) const noexcept
    {
        return asset == o.asset && id == o.id && cutBeats == o.cutBeats && cutFramesPerBeat == o.cutFramesPerBeat &&
               controls == o.controls && countBeats == o.countBeats && name == o.name;
    }
};
using Session = std::array<PadTake, engine::kTakes>;

class History
{
public:
    explicit History(AudioPool& pool) : pool_(pool) {}
    History(const History&) = delete;
    History& operator=(const History&) = delete;
    ~History() { clear(0); }

    const Session& current() const noexcept { return current_; }
    std::size_t undoSteps() const noexcept { return undo_.size(); }
    std::size_t redoSteps() const noexcept { return redo_.size(); }

    // `now` becomes the current session, a new step, when it differs from it. What could be redone is gone. `sent`
    // is the engine's command count, for the pool to know when the audio let go is no longer read.
    bool commit(const Session& now, std::uint32_t sent)
    {
        if (now == current_)
            return false;
        for (const auto& p : now)
            if (! p.empty())
                pool_.retain(p.asset);
        undo_.push_back(current_);
        current_ = now;
        for (auto& s : redo_)
            release(s, sent);
        redo_.clear();
        while (undo_.size() > kHistorySteps)
            dropOldest(sent);
        return true;
    }

    // The session to go back to, now the current one, or nullptr when there is none.
    const Session* undo() { return step(undo_, redo_); }
    const Session* redo() { return step(redo_, undo_); }

    // Lets go of the oldest step, what could be undone first, then what could be redone furthest. False when only
    // the current session is left.
    bool dropOldest(std::uint32_t sent)
    {
        auto& from = ! undo_.empty() ? undo_ : redo_;
        if (from.empty())
            return false;
        auto& oldest = &from == &undo_ ? undo_.front() : redo_.front();
        release(oldest, sent);
        from.pop_front();
        return true;
    }

    // Everything let go, the current session empty: a loaded session starts its own history.
    void clear(std::uint32_t sent)
    {
        for (auto& s : undo_)
            release(s, sent);
        for (auto& s : redo_)
            release(s, sent);
        release(current_, sent);
        undo_.clear();
        redo_.clear();
        current_ = {};
    }

private:
    // The redo stack's front is its oldest: the newest step is at the back of both.
    const Session* step(std::deque<Session>& from, std::deque<Session>& to)
    {
        if (from.empty())
            return nullptr;
        to.push_back(current_);
        current_ = from.back();
        from.pop_back();
        return &current_;
    }
    void release(const Session& s, std::uint32_t sent)
    {
        for (const auto& p : s)
            if (! p.empty())
                pool_.release(p.asset, sent);
    }

    AudioPool& pool_;
    Session current_{};
    std::deque<Session> undo_, redo_;
};
} // namespace app
