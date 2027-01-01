// The Pro DJ Link packets Rephrase reads and sends, as plain data: no sockets, no clock, so they are tested on the
// host (tests/link_test.cpp).
//
// The layouts are those of Deep Symmetry's public analysis of the protocol (djl-analysis), as Deckbench uses
// them. Every packet starts with the magic "Qspt1WmJOL" and its type at 0x0a.
//
//   UDP 50000  keep-alive (type 0x06, 0x36 bytes): the name at 0x0c, the device number at 0x24, the MAC at 0x26, the
//              address at 0x2c, the devices it knows at 0x30, the kind at 0x34. Every device, every 1.5 to 2 s
//   UDP 50001  beat (type 0x28): the player at 0x21, the pitch at 0x55, the BPM x 100 at 0x5a, the beat in the bar
//              at 0x5c. At each beat a player plays
//   UDP 50002  CDJ status (type 0x0a): the player at 0x21, the track at 0x28-0x2f, the play state at 0x7b, the flags
//              at 0x89, the pitch at 0x8c, the BPM x 100 at 0x92, the beat in the track at 0xa0, the beat in the bar
//              at 0xa6, and on a CDJ-3000 (0x200 bytes) its loop at 0x1b6, 0x1be and 0x1c8. Every 200 ms, to the
//              devices that announce themselves
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace prolink
{
inline constexpr std::uint16_t kAnnouncePort = 50000, kBeatPort = 50001, kStatusPort = 50002;
inline constexpr std::uint32_t kPitchNormal = 0x100000; // the pitch field at 0 %
inline constexpr int kMaxPlayer = 6;                    // players are numbered 1 to 6

using Address = std::array<std::uint8_t, 4>;
using Mac = std::array<std::uint8_t, 6>;
using Name = std::array<char, 21>; // NUL-terminated, printable ASCII only

// The flags of a status (0x89).
enum StatusFlag : std::uint8_t
{
    kOnAir = 0x08,
    kSync = 0x10,
    kMaster = 0x20,
    kPlaying = 0x40,
};

// The play state of a status (0x7b).
enum PlayState : std::uint8_t
{
    kNoTrack = 0,
    kLoading = 2,
    kPlayingState = 3,
    kLooping = 4,
    kPaused = 5,
    kCued = 6,
    kCuePlaying = 7,
};

struct Keepalive
{
    int number = 0;
    Name name{};
    Address address{};
    Mac mac{};
    bool mixer = false; // a DJM says 2 at 0x25 and 3 at 0x34
};

struct Status
{
    int number = 0;
    Name name{};
    std::uint32_t trackId = 0;    // the rekordbox id, 0 for none
    int source = 0, slot = 0;     // the player the track came from, and its slot
    bool sd = false, usb = false; // a drive is in its slot
    int state = kNoTrack;
    std::uint8_t flags = 0;
    std::uint32_t pitch = kPitchNormal;
    int bpm100 = -1;        // the track's BPM x 100, -1 when unknown
    std::uint32_t beat = 0; // the beat in the track from 1, 0 when unknown
    int barBeat = 0;        // 1 to 4, 0 when unknown
    // A CDJ-3000's loop while it plays one: its start and end in ms, and its length in beats (0 under a beat).
    bool loop = false;
    double loopStartMs = 0, loopEndMs = 0;
    int loopBeats = 0;

    double tempo() const noexcept; // what it plays at: the BPM times the pitch, 0 when unknown
};

struct Beat
{
    int number = 0;
    int barBeat = 0; // 1 to 4
    std::uint32_t pitch = kPitchNormal;
    int bpm100 = -1;
};

std::optional<Keepalive> parseKeepalive(std::span<const std::uint8_t> p) noexcept;
std::optional<Status> parseStatus(std::span<const std::uint8_t> p) noexcept;
std::optional<Beat> parseBeat(std::span<const std::uint8_t> p) noexcept;

// A keep-alive for a device that announces itself as `name` (up to 20 characters), number `number`, at `address`.
// `peers` is the number of devices it knows, itself included.
std::array<std::uint8_t, 0x36> makeKeepalive(std::string_view name, int number, Address address, Mac mac,
                                             int peers) noexcept;

// The pitch field as a change in percent: 0x100000 is 0 %, 0x200000 is +100 %.
double pitchPercent(std::uint32_t pitch) noexcept;
} // namespace prolink
