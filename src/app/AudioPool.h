// The takes' audio, kept on the UI thread. It holds two kinds of frames.
//
// Recording buffers are as long as the longest take, and the engine cuts takes into them. The pads share them. One is
// made and zeroed the first time it is needed, so every page is mapped, and it is kept. Which one is free is read from
// the takes' snapshot each time, never kept from their events, so a late or lost event cannot hand out frames a take
// still plays, fades out from or records into. The engine refuses those all the same.
//
// Assets are whole takes, copied to their exact size, which the engine then reads in place of the recording buffer.
// An asset never changes. Whatever keeps a take (the pads, the undo history, a saved session) holds a reference to
// it, and it goes once nothing holds it and the engine no longer reads it.
//
// Plain code for the UI thread, tested on the host (tests/takes_test.cpp).
#pragma once

#include "engine/Stems.h"
#include "engine/TakesSnapshot.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace app
{
// The takes' memory, recording buffers and assets together. An asset that would go over it is not made, and its take
// plays on from its recording buffer.
inline constexpr std::size_t kAudioBudgetBytes = std::size_t{320} << 20;
// The recording buffers kept free for the next cuts, made and zeroed already. The others go.
inline constexpr int kSpareRecordings = 2;

class AudioPool
{
public:
    // An asset, checked by generation: a handle to one that went finds nothing, even once its place is reused.
    struct Handle
    {
        std::uint32_t index = 0;
        std::uint32_t generation = 0; // 0: none
        bool valid() const noexcept { return generation != 0; }
        bool operator==(const Handle&) const = default;
    };

    // A recording buffer `floats` long, free in the snapshot `s`, or nullptr when none is free and no memory is left.
    // `sent` is the engine's command count before the one that will use it: until the snapshot has taken that
    // command, the buffer is kept for it.
    float* recording(const engine::TakesSnapshot& s, std::size_t floats, std::uint32_t sent)
    {
        for (auto& r : recording_)
            if (r.frames.size() >= floats && ! read(s, r.frames.data()) && ! pending(s, r.claimedAt))
            {
                r.claimedAt = sent;
                return r.frames.data();
            }
        // Over the budget while assets share it: refused, for the history to let go of some first. The recording
        // buffers alone may go over it, every pad with a take and a new one cut at the slowest tempo.
        if (bytes_ > 0 && recordingBytes() + bytes_ + floats * sizeof(float) > kAudioBudgetBytes)
            return nullptr;
        try
        {
            Recording r;
            r.frames.assign(floats, 0.0f);
            r.claimedAt = sent;
            recording_.push_back(std::move(r));
            ++made_;
            return recording_.back().frames.data();
        }
        catch (const std::bad_alloc&)
        {
            return nullptr;
        }
    }

    // How many recording buffers have been made so far: a claim that raised it took the time to zero one.
    int made() const noexcept { return made_; }

    // A whole take's `length` frames, stereo, copied into a new asset held once. Invalid when it does not fit.
    Handle add(const float* frames, std::uint32_t length)
    {
        const std::size_t floats = 2 * static_cast<std::size_t>(length);
        if (frames == nullptr || length == 0 || ! fits(floats * sizeof(float)))
            return {};
        std::unique_ptr<float[]> copy(new (std::nothrow) float[floats]);
        if (copy == nullptr)
            return {};
        std::memcpy(copy.get(), frames, floats * sizeof(float));
        auto at = std::find_if(assets_.begin(), assets_.end(), [](const Asset& a) { return a.frames == nullptr; });
        if (at == assets_.end())
        {
            assets_.emplace_back();
            at = assets_.end() - 1;
        }
        at->frames = std::move(copy);
        at->length = length;
        at->refs = 1;
        at->generation = nextGeneration_++;
        if (nextGeneration_ == 0)
            nextGeneration_ = 1;
        bytes_ += floats * sizeof(float);
        return {static_cast<std::uint32_t>(at - assets_.begin()), at->generation};
    }

    // The asset's frames, for the engine, or nullptr when the handle finds none. They never change.
    float* frames(Handle h) noexcept
    {
        Asset* a = find(h);
        return a != nullptr ? a->frames.get() : nullptr;
    }
    std::uint32_t length(Handle h) const noexcept
    {
        const Asset* a = find(h);
        return a != nullptr ? a->length : 0;
    }

    // The asset's stems, engine::kStemChannels floats a frame (engine/Stems.h), once it is split. They stay with it,
    // so whatever holds the take holds them too. False when there is no room for them or the asset has gone.
    // Room kept for them is let go first.
    bool attachStems(Handle h, std::unique_ptr<float[]> stems) noexcept
    {
        unreserveStems(h);
        Asset* a = find(h);
        if (a == nullptr || a->stems != nullptr || stems == nullptr || ! fits(stemBytes(a->length)))
            return false;
        a->stems = std::move(stems);
        bytes_ += stemBytes(a->length);
        return true;
    }
    const float* stems(Handle h) const noexcept
    {
        const Asset* a = find(h);
        return a != nullptr ? a->stems.get() : nullptr;
    }
    // Keeps room for the stems of an asset that is being split, until they come or unreserveStems(). Only a live
    // recording may take it. Whoever asks holds the asset meanwhile. False when there is none.
    bool reserveStems(Handle h) noexcept
    {
        Asset* a = find(h);
        if (a == nullptr || a->stems != nullptr || a->reserved || ! fits(stemBytes(a->length)))
            return false;
        a->reserved = true;
        reserved_ += stemBytes(a->length);
        return true;
    }
    void unreserveStems(Handle h) noexcept
    {
        Asset* a = find(h);
        if (a == nullptr || ! a->reserved)
            return;
        a->reserved = false;
        reserved_ -= stemBytes(a->length);
    }
    // The memory the stems of `length` frames take, and whether there is room for as much
    static std::size_t stemBytes(std::uint32_t length) noexcept
    {
        return static_cast<std::size_t>(engine::kStemChannels) * length * sizeof(float);
    }
    bool fits(std::size_t bytes) const noexcept
    {
        return recordingBytes() + bytes_ + reserved_ + bytes <= kAudioBudgetBytes;
    }

    void retain(Handle h) noexcept
    {
        if (Asset* a = find(h))
            ++a->refs;
    }
    // One holder lets go. `sent` is the engine's command count by then: every command that could name it is in it.
    void release(Handle h, std::uint32_t sent) noexcept
    {
        Asset* a = find(h);
        if (a == nullptr || a->refs == 0)
            return;
        if (--a->refs == 0)
            a->releasedAt = sent;
    }

    // The assets nothing holds, once the snapshot shows the engine has taken every command that could name them and
    // reads none of them, are freed. So are the free recording buffers beyond the spares.
    void collect(const engine::TakesSnapshot& s) noexcept
    {
        int spares = 0;
        for (auto r = recording_.begin(); r != recording_.end();)
            if (read(s, r->frames.data()) || pending(s, r->claimedAt) || ++spares <= kSpareRecordings)
                ++r;
            else
                r = recording_.erase(r);
        for (auto& a : assets_)
            if (a.frames != nullptr && a.refs == 0 && static_cast<std::int32_t>(s.applied - a.releasedAt) >= 0 &&
                ! read(s, a.frames.get()))
            {
                bytes_ -= 2 * static_cast<std::size_t>(a.length) * sizeof(float);
                if (a.stems != nullptr)
                    bytes_ -= stemBytes(a.length);
                a.frames.reset();
                a.stems.reset();
                a.length = 0;
            }
    }

    std::size_t assetBytes() const noexcept { return bytes_; }
    std::size_t recordingBytes() const noexcept
    {
        std::size_t n = 0;
        for (const auto& r : recording_)
            n += r.frames.size() * sizeof(float);
        return n;
    }

private:
    struct Recording
    {
        std::vector<float> frames;
        std::uint32_t claimedAt = 0;
    };
    struct Asset
    {
        std::unique_ptr<float[]> frames;
        std::unique_ptr<float[]> stems; // null until it is split
        std::uint32_t length = 0;
        std::uint32_t refs = 0;
        std::uint32_t generation = 0;
        std::uint32_t releasedAt = 0;
        bool reserved = false; // room is kept for its stems
    };

    // A take plays, fades out from or records into `frames`
    static bool read(const engine::TakesSnapshot& s, const float* frames) noexcept
    {
        return std::any_of(s.takes.begin(), s.takes.end(),
                           [&](const engine::TakeInfo& t) { return t.buffer == frames || t.nextBuffer == frames; });
    }
    // Claimed for a command the snapshot has not taken yet
    static bool pending(const engine::TakesSnapshot& s, std::uint32_t claimedAt) noexcept
    {
        return static_cast<std::int32_t>(s.applied - claimedAt) <= 0;
    }
    const Asset* find(Handle h) const noexcept
    {
        if (! h.valid() || h.index >= assets_.size())
            return nullptr;
        const Asset& a = assets_[h.index];
        return a.frames != nullptr && a.generation == h.generation ? &a : nullptr;
    }
    Asset* find(Handle h) noexcept { return const_cast<Asset*>(std::as_const(*this).find(h)); }

    std::vector<Recording> recording_;
    std::vector<Asset> assets_;
    std::size_t bytes_ = 0;
    std::size_t reserved_ = 0; // kept for the stems to come
    std::uint32_t nextGeneration_ = 1;
    int made_ = 0;
};
} // namespace app
