// What Rephrase knows of the players on the link, from the packets it hears: plain code with the time passed in, so
// it is tested on the host (tests/link_test.cpp). The link thread owns it (link/Link.h) and publishes its Snapshot.
#pragma once

#include "link/LoopTracker.h"
#include "link/Packets.h"

#include <array>
#include <cstdint>

namespace prolink
{
inline constexpr double kGoneMs = 5000; // a device not heard from for this long has left the link
// A beat packet is late by its way on the network, never early: one later than the beats so far place it moves their
// time by this part of its lateness, an earlier one all the way. Further off than kBeatJumpMs, the beats start over.
// They start over too after a new track or a start from a stop, from its first beat.
inline constexpr double kLaterBeat = 0.1;
inline constexpr double kBeatJumpMs = 20;

// A player as the UI sees it. Plain data: it crosses threads by copy.
struct Player
{
    bool present = false;   // heard from in the last kGoneMs
    bool hasStatus = false; // its status has come (a player sends it only to devices that announce themselves)
    Name name{};
    Address address{};
    bool sd = false, usb = false; // a drive is in its slot
    int state = kNoTrack;
    bool hasTrack = false;
    // Its track: the rekordbox id (0 for none), the player whose drive has it and the slot (link/Titles.h)
    std::uint32_t trackId = 0;
    int trackSource = 0, trackSlot = 0;
    // Who has the track, the slot and its id in one number, 0 for none: a new track on the same player is another
    std::uint64_t track() const noexcept
    {
        return trackId == 0 ? 0
                            : static_cast<std::uint64_t>(trackSource & 0xff) << 40 |
                                  static_cast<std::uint64_t>(trackSlot & 0xff) << 32 | trackId;
    }
    bool playing = false, onAir = false, master = false, sync = false;
    double tempo = 0;       // what it plays at, BPM. 0 when unknown
    double pitch = 0;       // percent
    std::uint32_t beat = 0; // in the track, from 1. 0 when unknown
    int barBeat = 0;        // 1 to 4, 0 when unknown
    double barBeatMs = 0;   // when the beat in the bar last changed (a beat packet is on the beat)
    // The last beat packet: its time (from the arrivals, as kLaterBeat says), its beat in the bar, and its beat in
    // the track from the statuses around it (0 when they do not say). The takes are timed from it.
    double beatMs = 0;
    int beatBar = 0;
    std::uint32_t beatTrack = 0;
    // Its loop: looping is the play state. The length in beats and the first beat are 0 when not known. A CDJ-3000
    // says its length. Other players' loops are found from their beats (LoopTracker).
    bool looping = false;
    std::uint32_t loopBeats = 0, loopFirst = 0;
    double heardMs = 0;
};

struct Snapshot
{
    std::array<Player, kMaxPlayer + 1> players{}; // by number, [0] unused
    int devices = 0;                              // other devices on the link: mixers, computers
};

class Players
{
public:
    // Packets from the address they came from. The link leaves out Rephrase's own keep-alives.
    void keepalive(const Keepalive& k, Address from, double nowMs) noexcept;
    void status(const Status& s, Address from, double nowMs) noexcept;
    void beat(const Beat& b, Address from, double nowMs) noexcept;
    // Forgets what has not been heard from for kGoneMs.
    void expire(double nowMs) noexcept;

    const Snapshot& snapshot() const noexcept { return snapshot_; }
    // A device other than `self` that announced `number` in the last kGoneMs.
    bool numberInUse(int number, Address self, double nowMs) const noexcept;
    int count() const noexcept; // the players present

private:
    Player* heard(int number, Address from, double nowMs) noexcept;

    Snapshot snapshot_;
    std::array<LoopTracker, kMaxPlayer + 1> loops_{};
    struct Counted // a player's last status's beat in the track and in the bar
    {
        std::uint32_t beat = 0;
        int barBeat = 0;
        double sinceMs = 0; // when it was first on that beat
    };
    std::array<Counted, kMaxPlayer + 1> counted_{};
    // Since its last status: its last beat's arrival, if one came. A new track or a start puts the beats there when it
    // came just before, its first beat. Else its next beat starts them over.
    struct Arrival
    {
        bool beat = false;
        double ms = 0;
    };
    std::array<Arrival, kMaxPlayer + 1> arrival_{};
    std::array<bool, kMaxPlayer + 1> restart_{};
    struct Device
    {
        Address address{};
        double heardMs = -1;
    };
    std::array<Device, 128> devices_{}; // every number announced, players too
};
} // namespace prolink
