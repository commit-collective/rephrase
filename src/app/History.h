// The session's undo history: the pads' takes and the snapshots as each edit left them. An edit is a take recorded,
// re-recorded or deleted, a knob turned, a snapshot stored, or one armed that changed a take or its knobs. Playing
// them (launch, stop, cue, the transport) is never a step. A step that brought a take to MAIN with its stems says so,
// since its takes only make sense together with the launch.
//
// A step holds the takes by reference to their assets in the pool, never their audio: each session the history
// keeps holds one reference to each of its assets, and each snapshot one to each of its own, shared by the steps
// that have it. When memory runs short, the oldest steps go first. A snapshot is never let go for memory.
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
#include <memory>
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

// A snapshot: the pads as they were when it was stored, their takes and knobs, and which of them played on MAIN.
// Stored in the step keys' 16 slots.
inline constexpr int kSnapshots = 16;
struct Snapshot
{
    Session pads{};
    std::uint32_t main = 0; // one bit each pad
    bool operator==(const Snapshot& o) const noexcept { return pads == o.pads && main == o.main; }
};
using Snapshots = std::array<std::shared_ptr<const Snapshot>, kSnapshots>; // none where a slot is empty

class History
{
public:
    explicit History(AudioPool& pool) : pool_(pool) {}
    History(const History&) = delete;
    History& operator=(const History&) = delete;
    ~History() { clear(0); }

    const Session& current() const noexcept { return current_.pads; }
    const Snapshots& snapshots() const noexcept { return current_.snapshots; }
    std::uint32_t launched() const noexcept { return current_.launched; } // the pads the last step brought to MAIN
    std::size_t undoSteps() const noexcept { return undo_.size(); }
    std::size_t redoSteps() const noexcept { return redo_.size(); }

    // `now` becomes the current session, a new step, when it differs from it. What could be redone is gone. `sent`
    // is the engine's command count, for the pool to know when the audio let go is no longer read. `launched`: the
    // pads the step brought to MAIN, one bit each. A launch is a step even when no pad differs.
    bool commit(const Session& now, std::uint32_t sent, std::uint32_t launched = 0)
    {
        if (now == current_.pads && launched == 0)
            return false;
        retain(now);
        undo_.push_back(current_);
        current_.pads = now;
        current_.launched = launched;
        forget(sent);
        return true;
    }
    // The last step becomes `now` and `launched`, while the pads still wait for it. False when nothing is left of it,
    // the step gone.
    bool amend(const Session& now, std::uint32_t sent, std::uint32_t launched)
    {
        retain(now);
        release(current_.pads, sent);
        current_.pads = now;
        current_.launched = launched;
        if (launched != 0 || undo_.empty() || undo_.back().pads != now)
            return true;
        release(current_, sent);
        current_ = undo_.back();
        undo_.pop_back();
        return false;
    }
    // A loaded session's pads and snapshots, the current ones, a step of their own. The snapshots are new, held by
    // nothing else the history keeps.
    void load(const Session& pads, const Snapshots& snapshots, std::uint32_t sent)
    {
        retain(pads);
        for (const auto& snap : snapshots)
            if (snap != nullptr)
                retain(snap->pads);
        undo_.push_back(current_);
        current_ = {pads, snapshots, 0};
        forget(sent);
    }
    // A snapshot stored in its slot, `index` 0 to 15, a step of its own when it differs from the one there
    bool store(int index, const Snapshot& s, std::uint32_t sent)
    {
        auto& slot = current_.snapshots.at(static_cast<std::size_t>(index));
        if (slot != nullptr && *slot == s)
            return false;
        retain(current_.pads); // in the step kept and in the new one
        retain(s.pads);
        undo_.push_back(current_);
        current_.launched = 0;
        slot = std::make_shared<const Snapshot>(s);
        forget(sent);
        return true;
    }

    // The snapshot in slot `index` deleted, a step of its own. False when the slot is empty.
    bool remove(int index, std::uint32_t sent)
    {
        auto& slot = current_.snapshots.at(static_cast<std::size_t>(index));
        if (slot == nullptr)
            return false;
        retain(current_.pads); // in the step kept and in the new one
        undo_.push_back(current_);
        current_.launched = 0;
        slot = nullptr;
        forget(sent);
        return true;
    }

    // The pads to go back to, now the current ones, or nullptr when there is none. The snapshots go back with them.
    const Session* undo() { return step(undo_, redo_); }
    const Session* redo() { return step(redo_, undo_); }

    // Lets go of the oldest step, what could be undone first, then what could be redone furthest. False when only
    // the current session is left.
    bool dropOldest(std::uint32_t sent)
    {
        auto& from = ! undo_.empty() ? undo_ : redo_;
        if (from.empty())
            return false;
        release(from.front(), sent);
        from.pop_front();
        return true;
    }
    // The snapshots, one bit each, that hold a take the pads do not: their audio stays once the steps are gone
    std::uint32_t holding() const noexcept
    {
        std::uint32_t mask = 0;
        for (std::size_t i = 0; i < current_.snapshots.size(); ++i)
            if (const auto& s = current_.snapshots[i]; s != nullptr)
                for (const auto& p : s->pads)
                    if (! p.empty() && ! onPads(p.asset))
                        mask |= 1u << i;
        return mask;
    }

    // Everything let go, the current session empty: a loaded session starts its own history.
    void clear(std::uint32_t sent)
    {
        while (dropOldest(sent))
            ;
        release(current_, sent);
        current_ = {};
    }

private:
    struct Step
    {
        Session pads{};
        Snapshots snapshots{};
        std::uint32_t launched = 0; // the pads it brought to MAIN from the step before
    };
    // The redo stack's front is its oldest: the newest step is at the back of both.
    const Session* step(std::deque<Step>& from, std::deque<Step>& to)
    {
        if (from.empty())
            return nullptr;
        to.push_back(current_);
        current_ = from.back();
        from.pop_back();
        return &current_.pads;
    }
    // A new step: what could be redone is gone, and the oldest steps past the limit
    void forget(std::uint32_t sent)
    {
        while (! redo_.empty())
        {
            release(redo_.back(), sent);
            redo_.pop_back();
        }
        while (undo_.size() > kHistorySteps)
            dropOldest(sent);
    }
    bool onPads(AudioPool::Handle h) const noexcept
    {
        for (const auto& p : current_.pads)
            if (p.asset == h)
                return true;
        return false;
    }
    void retain(const Session& s)
    {
        for (const auto& p : s)
            if (! p.empty())
                pool_.retain(p.asset);
    }
    void release(const Session& s, std::uint32_t sent)
    {
        for (const auto& p : s)
            if (! p.empty())
                pool_.release(p.asset, sent);
    }
    // Before the step goes. A snapshot's assets go with the last step that has it: one step at a time, each one
    // gone before the next is let go.
    void release(const Step& s, std::uint32_t sent)
    {
        release(s.pads, sent);
        for (const auto& snap : s.snapshots)
            if (snap != nullptr && snap.use_count() == 1)
                release(snap->pads, sent);
    }
    AudioPool& pool_;
    Step current_{};
    std::deque<Step> undo_, redo_;
};
} // namespace app
