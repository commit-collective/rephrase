// The session's undo history: the pads' takes and the snapshots as each edit left them. An edit is a take recorded,
// re-recorded or deleted, a knob turned, a snapshot stored, one armed that changed a take or its knobs, or an
// arrangement recorded or cleared. Playing
// them (launch, stop, cue, the transport) is never a step. A step that brought a take to MAIN with its stems says so,
// since its takes only make sense together with the launch.
//
// A step holds the takes by reference to their assets in the pool, never their audio: each session the history
// keeps holds one reference to each of its assets, and each snapshot one to each of its own, shared by the steps
// that have it. When memory runs short, the oldest steps go first. A snapshot is never let go for memory.
//
// Plain code for the UI thread, tested on the host (tests/history_test.cpp).
#pragma once

#include "app/Arrangement.h"
#include "app/AudioPool.h"
#include "app/PadTake.h"
#include "engine/Looper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <utility>

namespace app
{
// The steps kept back. Their audio is the real limit, and the oldest go first when it runs short.
inline constexpr std::size_t kHistorySteps = 100;

// A snapshot: the pads as they were when it was stored, their takes and knobs, which of them played on MAIN,
// and how long MAIN's loop was and where in the bar, never what it held.
// The step keys hold one page of them at a time.
inline constexpr int kSnapshotsPerPage = 16;
inline constexpr int kSnapshotPages = 4;
inline constexpr int kSnapshots = kSnapshotsPerPage * kSnapshotPages;
struct Snapshot
{
    Session pads{};
    std::uint32_t main = 0;  // one bit each pad
    engine::LoopSpec loop{}; // MAIN's
    bool operator==(const Snapshot& o) const noexcept { return pads == o.pads && main == o.main && loop == o.loop; }
};
using Snapshots = std::array<std::shared_ptr<const Snapshot>, kSnapshots>; // none where a slot is empty

// No take, no snapshot and no arrangement, null for none: nothing a session would keep
inline bool holdsNothing(const Session& pads, const Snapshots& snapshots, const Arrangement* arrangement) noexcept
{
    return arrangement == nullptr &&
           std::all_of(pads.begin(), pads.end(), [](const PadTake& p) { return p.empty(); }) &&
           std::all_of(snapshots.begin(), snapshots.end(), [](const auto& s) { return s == nullptr; });
}

class History
{
public:
    explicit History(AudioPool& pool) : pool_(pool) {}
    History(const History&) = delete;
    History& operator=(const History&) = delete;
    ~History() { clear(0); }

    const Session& current() const noexcept { return current_.pads; }
    const Snapshots& snapshots() const noexcept { return current_.snapshots; }
    // None while nothing is arranged. Held by the history alone: look at it, do not keep it.
    const Arrangement* arrangement() const noexcept { return current_.arrangement.get(); }
    std::uint32_t launched() const noexcept { return current_.launched; } // the pads the last step brought to MAIN
    // Another number for each content the steps had: the same again when an undo or a redo brings it back. What only
    // plays, or moves the pads as follow(), keeps it.
    std::uint32_t revision() const noexcept { return current_.revision; }
    std::size_t undoSteps() const noexcept { return undo_.size(); }
    std::size_t redoSteps() const noexcept { return redo_.size(); }

    // `now` becomes the current session, a new step, when it differs from it. What could be redone is gone. `sent`
    // is the engine's command count, for the pool to know when the audio let go is no longer read. `launched`: the
    // pads the step brought to MAIN, one bit each. A launch is a step even when no pad differs.
    bool commit(const Session& now, std::uint32_t sent, std::uint32_t launched = 0)
    {
        if (now == current_.pads && launched == 0)
            return false;
        push(now, launched);
        forget(sent);
        return true;
    }
    // As commit(), for pads that wait for their bar and may be called off. What could be redone is kept aside until
    // landed(), and comes back when amend() leaves nothing of the step. The oldest step past the limit stays until
    // then.
    bool propose(const Session& now, std::uint32_t sent)
    {
        if (now == current_.pads)
            return false;
        push(now, 0);
        drop(aside_, sent);
        aside_.swap(redo_);
        return true;
    }
    // The pads are as the step proposed
    void landed(std::uint32_t sent)
    {
        drop(aside_, sent);
        limit(sent);
    }

    // The last step becomes `now` and `launched`, while the pads still wait for it. False when nothing is left of it,
    // the step gone.
    bool amend(const Session& now, std::uint32_t sent, std::uint32_t launched)
    {
        if (now != current_.pads)
            current_.revision = ! undo_.empty() && undo_.back().pads == now ? undo_.back().revision : ++lastRevision_;
        retain(now);
        release(current_.pads, sent);
        current_.pads = now;
        current_.launched = launched;
        if (launched != 0 || undo_.empty() || undo_.back().pads != now)
            return true;
        release(current_, sent);
        current_ = undo_.back();
        undo_.pop_back();
        if (redo_.empty())
            redo_.swap(aside_);
        return false;
    }
    // `now` in the place of the current session, no step of its own: the arrangement moves the pads as it plays
    void follow(const Session& now, std::uint32_t sent)
    {
        retain(now);
        release(current_.pads, sent);
        current_.pads = now;
        forget(sent);
    }

    // Another arrangement, or none, a step of its own
    void arrange(std::shared_ptr<const Arrangement> a, std::uint32_t sent)
    {
        retain(current_.pads); // in the step kept and in the new one
        if (a != nullptr)
            retain(*a);
        undo_.push_back(current_);
        current_.launched = 0;
        current_.revision = ++lastRevision_;
        current_.arrangement = std::move(a);
        forget(sent);
    }

    // A loaded session's pads, snapshots and arrangement, the current ones, a step of their own. They are new, held
    // by nothing else the history keeps.
    void load(const Session& pads, const Snapshots& snapshots, std::uint32_t sent,
              std::shared_ptr<const Arrangement> arrangement = nullptr)
    {
        if (arrangement != nullptr)
            retain(*arrangement);
        retain(pads);
        for (const auto& snap : snapshots)
            if (snap != nullptr)
                retain(snap->pads);
        undo_.push_back(current_);
        current_ = {pads, snapshots, std::move(arrangement), 0, ++lastRevision_};
        forget(sent);
    }
    // A snapshot stored in its slot, `index` from 0, a step of its own when it differs from the one there
    bool store(int index, const Snapshot& s, std::uint32_t sent)
    {
        auto& slot = current_.snapshots.at(static_cast<std::size_t>(index));
        if (slot != nullptr && *slot == s)
            return false;
        retain(current_.pads); // in the step kept and in the new one
        retain(s.pads);
        undo_.push_back(current_);
        current_.launched = 0;
        current_.revision = ++lastRevision_;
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
        current_.revision = ++lastRevision_;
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
        auto& from = ! undo_.empty() ? undo_ : ! aside_.empty() ? aside_ : redo_;
        if (from.empty())
            return false;
        release(from.front(), sent);
        from.pop_front();
        return true;
    }
    // The snapshots, one bit each, that hold a take the pads do not: their audio stays once the steps are gone
    std::uint64_t holding() const noexcept
    {
        static_assert(kSnapshots <= 64);
        std::uint64_t mask = 0;
        for (std::size_t i = 0; i < current_.snapshots.size(); ++i)
            if (const auto& s = current_.snapshots[i]; s != nullptr)
                for (const auto& p : s->pads)
                    if (! p.empty() && ! onPads(p.asset))
                        mask |= std::uint64_t{1} << i;
        return mask;
    }

    // Whether the arrangement holds a take the pads do not
    bool arrangementHolds() const noexcept
    {
        return current_.arrangement != nullptr &&
               std::any_of(current_.arrangement->takes.begin(), current_.arrangement->takes.end(),
                           [this](const PadTake& t) { return ! onPads(t.asset); });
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
        std::shared_ptr<const Arrangement> arrangement;
        std::uint32_t launched = 0; // the pads it brought to MAIN from the step before
        std::uint32_t revision = 0;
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
    void push(const Session& now, std::uint32_t launched)
    {
        retain(now);
        undo_.push_back(current_);
        if (now != current_.pads)
            current_.revision = ++lastRevision_;
        current_.pads = now;
        current_.launched = launched;
    }
    // A new step: what could be redone is gone, and the oldest steps past the limit
    void forget(std::uint32_t sent)
    {
        drop(redo_, sent);
        drop(aside_, sent);
        limit(sent);
    }
    void limit(std::uint32_t sent)
    {
        while (undo_.size() > kHistorySteps)
            dropOldest(sent);
    }
    void drop(std::deque<Step>& steps, std::uint32_t sent)
    {
        while (! steps.empty())
        {
            release(steps.back(), sent);
            steps.pop_back();
        }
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
    void retain(const Arrangement& a)
    {
        for (const auto& t : a.takes)
            pool_.retain(t.asset);
    }

    // Before the step goes. A snapshot's or an arrangement's assets go with the last step that has it: one step at a
    // time, each one gone before the next is let go.
    void release(const Step& s, std::uint32_t sent)
    {
        release(s.pads, sent);
        for (const auto& snap : s.snapshots)
            if (snap != nullptr && snap.use_count() == 1)
                release(snap->pads, sent);
        if (s.arrangement != nullptr && s.arrangement.use_count() == 1)
            for (const auto& t : s.arrangement->takes)
                pool_.release(t.asset, sent);
    }
    AudioPool& pool_;
    Step current_{};
    std::uint32_t lastRevision_ = 0;
    std::deque<Step> undo_, redo_;
    std::deque<Step> aside_; // what could be redone before the step proposed
};
} // namespace app
