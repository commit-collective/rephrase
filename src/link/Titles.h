// The title and artist of the track a deck plays, found as a player finds them: the status gives the player the track
// is from, its slot and its rekordbox id, and that player's drive has the export.pdb with the text (link/Library.h).
// Rephrase is not a player, and the older decks' database server answers only players, so it reads the file over NFS
// (link/Nfs.h). A file is read whole once and kept while its size and date stay the same.
//
// The same worker reads the waveforms of the decks' tracks: the track's row names its analysis files, which are read
// once (link/Analysis.h) and kept for a few tracks.
//
// Its own thread (Role::Link, never real-time): the UI asks for a track and reads the newest answer, neither waits.
#pragma once

#include "base/os/Thread.h"
#include "base/os/Udp.h"
#include "base/threads/ThreadMap.h"
#include "link/Analysis.h"
#include "link/Library.h"
#include "link/Packets.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

namespace prolink
{
// A track on the link: the address of the player whose drive has it, the slot, the rekordbox id.
struct TrackKey
{
    Address player{};
    int slot = 0;
    std::uint32_t id = 0;
    bool operator==(const TrackKey&) const = default;
};

struct TitleAnswer
{
    enum class State : std::uint8_t
    {
        None,    // nothing asked
        Reading, // the drive's database is being read
        Found,
        Failed, // not read, or the track is not in it: `error` says which
    };
    TrackKey key;
    State state = State::None;
    TrackText text;
    std::string error;
};

class NfsClient;

struct WaveAnswer
{
    TrackKey key;
    TitleAnswer::State state = TitleAnswer::State::None;
    std::shared_ptr<const TrackWave> wave; // when found
};

class Titles
{
public:
    Titles() = default;
    ~Titles();
    Titles(const Titles&) = delete;
    Titles& operator=(const Titles&) = delete;

    base::Result<void> start(const base::threads::ThreadMap& map);
    void stop() noexcept;

    // UI thread. Asks for a track, read from the address `own` (the link's). The same track again costs nothing, but
    // after a failure it is read again, after 2 s, then twice as long each time up to a minute.
    void want(base::os::Ipv4 own, const TrackKey& key);
    TitleAnswer answer() const;

    // UI thread. The waveforms of up to four tracks, one for each deck, retried as the title is.
    static constexpr int kWaves = 4;
    void wantWaves(base::os::Ipv4 own, const std::array<TrackKey, kWaves>& keys);
    WaveAnswer wave(int i) const;

    std::uint16_t portmapPort = 111;
    // For a bench whose decks serve no drive: a folder with ANLZ0000.DAT and ANLZ0000.EXT, read for every deck's
    // track instead. A track.wav in it is every deck's track. Set before start().
    std::string benchAnalysis;

private:
    void run();
    void lookUp(base::os::Ipv4 own, const TrackKey& key);
    void publish(TitleAnswer a);
    // The drive's export.pdb, read or kept. Read anew, the waveforms kept of that drive go: it may be another drive
    // in the same slot, whose tracks have the same numbers. Null with `error` when it does not read.
    const std::vector<std::uint8_t>* database(NfsClient& nfs, const TrackKey& key, std::string& error);
    void readWave(base::os::Ipv4 own, int i, const TrackKey& key);
    void publishWave(int i, const TrackKey& key, std::shared_ptr<const TrackWave> wave);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false, asked_ = false;
    std::atomic<bool> cancel_{false};
    base::os::Ipv4 own_;
    TrackKey wanted_;
    TitleAnswer answer_;
    int failures_ = 0; // in a row for this track
    std::chrono::steady_clock::time_point retryAt_{};
    bool titleAsked_ = false;

    struct WaveJob
    {
        WaveAnswer answer;
        int failures = 0;
        std::chrono::steady_clock::time_point retryAt{};
    };
    std::array<WaveJob, kWaves> waves_{};
    base::os::Ipv4 waveOwn_;
    std::map<std::tuple<Address, int, std::uint32_t>, std::shared_ptr<const TrackWave>> waveCache_; // the worker's own

    struct Cached
    {
        std::uint32_t size = 0, mtime = 0;
        std::vector<std::uint8_t> pdb;
    };
    std::map<std::tuple<Address, int>, Cached> cache_; // by drive. The worker's own
    base::os::Thread thread_;
};
} // namespace prolink
