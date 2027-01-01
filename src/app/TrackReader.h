// Stretches of the players' tracks, read from their drives for the takes (DIRECT). The files come over the network or
// from this machine on the bench, and are decoded on a thread of its own (Role::Tracks), as that takes a second or so.
// The UI thread says which track it may need, asks for the stretches and reads what became of them.
#pragma once

#include "app/DirectCut.h"
#include "base/os/Thread.h"
#include "base/os/Udp.h"
#include "base/threads/ThreadMap.h"
#include "engine/TrackSound.h"
#include "link/Titles.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace app
{
class TrackReader
{
public:
    // A deck's track: where it is, and what its analysis says
    struct Track
    {
        base::os::Ipv4 own; // the link's address here
        prolink::TrackKey key;
        std::uint16_t portmapPort = 111;
        std::shared_ptr<const prolink::TrackWave> wave;
    };
    struct Job
    {
        std::uint32_t ticket = 0;
        Track track;
        DirectCut cut;
        std::uint32_t rate = 0;
    };
    struct Result
    {
        std::uint32_t ticket = 0;
        std::vector<float> audio; // the take, stereo. Empty when it failed
        std::string error;        // why, to show
    };
    enum class State : std::uint8_t
    {
        Unknown, // not opened yet
        Ready,
        Failed, // it does not open. Tried again after kRetry
    };

    explicit TrackReader(const base::threads::ThreadMap& map);
    ~TrackReader(); // gives up on what is being read
    TrackReader(const TrackReader&) = delete;
    TrackReader& operator=(const TrackReader&) = delete;

    // UI thread, on each frame of the screen. Opens these tracks ahead of their first take, in this order, when nothing
    // else is asked for. They replace those it was told before, and stay open as long as they are in the list.
    void prepare(std::vector<Track> tracks);
    State state(const Track& track) const;
    // Has the job's track read. Its result comes in popResult(), whatever happens.
    void read(Job job);
    void cancel(std::uint32_t ticket); // not read when it has not begun
    bool popResult(Result& out);
    // Keeps a part of a track in PHONES' ring, for it to be heard (engine/TrackSound.h). Asked for on each frame of the
    // screen, and read between the takes. `to` null: none.
    struct Feed
    {
        Track track;
        std::uint8_t id = 0; // the ring's for this track
        double fromMs = 0, toMs = 0;
        engine::TrackSound* to = nullptr;
    };
    void feed(Feed f);

private:
    struct OpenTrack;
    static constexpr std::chrono::seconds kRetry{10};
    static constexpr std::size_t kKept = 5; // open tracks, one for each deck and one from LIBRARY

    void run();
    OpenTrack* open(const Track& track, std::string& error);
    void close(const prolink::TrackKey& key);
    Result perform(const Job& job);
    static bool hungry(const Feed& f) noexcept; // a part of it is still to read
    std::string fill(const Feed& f);            // a piece more. What went wrong
    void note(const Track& track, State state); // for state()
    // Under the lock: the first of the tracks told that is not open and did not just fail, null for none
    const Track* unopened() const;
    void forget(const prolink::TrackKey& key);

    // A track of another drive in the same slot may have the same key. Its analysis is another one, read anew.
    struct Known
    {
        prolink::TrackKey key;
        std::shared_ptr<const prolink::TrackWave> wave;
        State state = State::Unknown;
        std::chrono::steady_clock::time_point since;
    };
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::deque<Result> results_;
    std::deque<Known> known_; // the last few tracks, the newest at the end
    Feed feed_;
    std::vector<Track> wanted_;
    std::atomic<bool> stop_{false};
    std::list<std::unique_ptr<OpenTrack>> open_; // the worker's own, the last used at the end
    base::os::Thread thread_;
};
} // namespace app
