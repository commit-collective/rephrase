// The title and artist of the track a deck plays, found as a player finds them: the status gives the player the track
// is from, its slot and its rekordbox id, and that player's drive has the export.pdb with the text (link/Library.h).
// rephrase is not a player, and the older decks' database server answers only players, so it reads the file over NFS
// (link/Nfs.h). A file is read whole once and kept while its size and date stay the same.
//
// Its own thread (Role::Link, never real-time): the UI asks for a track and reads the newest answer, neither waits.
#pragma once

#include "base/os/Thread.h"
#include "base/os/Udp.h"
#include "base/threads/ThreadMap.h"
#include "link/Library.h"
#include "link/Packets.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

namespace prolink
{
// A track on the link: the address of the player whose drive has it, the slot, the rekordbox id.
struct TrackKey
{
    Address player {};
    int slot = 0;
    std::uint32_t id = 0;
    bool operator== (const TrackKey&) const = default;
};

struct TitleAnswer
{
    enum class State : std::uint8_t
    {
        None,    // nothing asked
        Reading, // the drive's database is being read
        Found,
        Failed,  // not read, or the track is not in it: `error` says which
    };
    TrackKey key;
    State state = State::None;
    TrackText text;
    std::string error;
};

class Titles
{
public:
    Titles() = default;
    ~Titles();
    Titles(const Titles&) = delete;
    Titles& operator= (const Titles&) = delete;

    base::Result<void> start(const base::threads::ThreadMap& map);
    void stop() noexcept;

    // UI thread. Asks for a track, read from the address `own` (the link's). The same track again costs nothing, but
    // after a failure it is read again, after 2 s, then twice as long each time up to a minute.
    void want(base::os::Ipv4 own, const TrackKey& key);
    TitleAnswer answer() const;

    std::uint16_t portmapPort = 111;

private:
    void run();
    void lookUp(base::os::Ipv4 own, const TrackKey& key);
    void publish(TitleAnswer a);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false, asked_ = false;
    std::atomic<bool> cancel_ {false};
    base::os::Ipv4 own_;
    TrackKey wanted_;
    TitleAnswer answer_;
    int failures_ = 0; // in a row for this track
    std::chrono::steady_clock::time_point retryAt_ {};

    struct Cached
    {
        std::uint32_t size = 0, mtime = 0;
        std::vector<std::uint8_t> pdb;
    };
    std::map<std::tuple<Address, int>, Cached> cache_; // by drive. The worker's own
    base::os::Thread thread_;
};
} // namespace prolink
