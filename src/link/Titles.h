// The title and artist of the track a deck plays, found as a player finds them: the status gives the player the track
// is from, its slot and its rekordbox id, and that player's drive has the export.pdb with the text (link/Library.h).
// Rephrase is not a player, and the older decks' database server answers only players, so it reads the file over NFS
// (link/Nfs.h). A file is read whole once and kept while its size and date stay the same.
//
// The same worker reads the waveforms of the decks' tracks: the track's row names its analysis files, which are read
// once (link/Analysis.h) and kept for a few tracks.
//
// It lists all the tracks of a drive too, a player's or this unit's own stick, whose files it reads from the disk.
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
// A drive with rekordbox tracks: the address of the player it is in and the slot, or this unit's own stick.
struct Drive
{
    Address player{};
    int slot = 0;
    bool operator==(const Drive&) const = default;
};
inline constexpr int kSdSlot = 2, kUsbSlot = 3;
inline constexpr Drive kOwnStick{{}, kUsbSlot};

// A track on a drive, by its rekordbox id.
struct TrackKey
{
    Address player{};
    int slot = 0;
    std::uint32_t id = 0;
    bool operator==(const TrackKey&) const = default;
    Drive drive() const noexcept { return {player, slot}; }
    bool own() const noexcept { return drive() == kOwnStick; }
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

class DriveFiles;

struct WaveAnswer
{
    TrackKey key;
    TitleAnswer::State state = TitleAnswer::State::None;
    std::shared_ptr<const TrackWave> wave; // when found
    bool gone = false;                     // the drive in its place is another: only for the track picked from a list
};

// The tracks of a drive.
struct ListAnswer
{
    Drive drive;
    TitleAnswer::State state = TitleAnswer::State::None;
    std::shared_ptr<const Listing> listing; // when found, and the last one while the drive is read again
    std::string error;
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

    // UI thread. The waveforms of the decks' tracks and of one from a drive's list, retried as the title is.
    static constexpr int kDeckWaves = 4, kListedWave = 4, kWaves = 5;
    void wantWaves(base::os::Ipv4 own, const std::array<TrackKey, kWaves>& keys);
    WaveAnswer wave(int i) const;

    // UI thread. Reads the list of a drive's tracks, again each time it is asked.
    void wantList(base::os::Ipv4 own, const Drive& drive);
    ListAnswer list() const;

    // UI thread. A drive was put in: what was read there is read again when it is not the same one. Nothing when
    // nothing was. Tried again as the titles are.
    void recheck(const Drive& drive);

    // The path of this unit's stick, empty without one. Set before start().
    std::string stick;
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
    const std::vector<std::uint8_t>* database(DriveFiles& files, const Drive& drive, std::string& error);
    void dropSwapped(const Drive& drive, const std::vector<std::uint8_t>& pdb);
    void readAgain(base::os::Ipv4 own, const Drive& drive);
    void readList(base::os::Ipv4 own, const Drive& drive);
    void readWave(base::os::Ipv4 own, int i, const TrackKey& key);
    void publishWave(int i, const TrackKey& key, std::shared_ptr<const TrackWave> wave);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false, asked_ = false;
    std::atomic<bool> cancel_{false}; // ends the read there is
    Drive read_;                      // the drive it is of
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
    struct Recheck
    {
        Drive drive;
        bool due = true;
        int failures = 0;
        std::chrono::steady_clock::time_point retryAt{};
    };
    std::vector<Recheck> rechecks_;
    base::os::Ipv4 waveOwn_;
    ListAnswer list_;
    base::os::Ipv4 listOwn_;
    bool listAsked_ = false;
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
