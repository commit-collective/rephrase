// rephrase on Pro DJ Link: it follows the players, and plays no part in the link yet (no tempo master, no sync
// commands, no status of its own).
//
// How it announces itself. A player sends its status only to the devices that announce themselves with keep-alives,
// while its keep-alives and beats are broadcast. So rephrase sends a keep-alive every 1.5 s and nothing else, as a
// device numbered outside the players' 1 to 6: it takes no player number, so no channel of the mixer, and a deck
// keeps its number. That is how Deckbench's observer and its presence watch real players (number 7). It listens for
// 2 s first, and takes the first number from `number` up (7 to 15) that no other device announces. It moves on if
// another device announces it later. A player's database answers only players 1 to 4 on the older decks, which
// matters once rephrase reads tracks, not now.
//
// Its own thread (Role::Link, never real-time) owns the sockets and the Players table, and publishes a Snapshot after
// every batch of packets. The UI reads the newest through a triple buffer: neither side waits.
#pragma once

#include "base/os/Event.h"
#include "base/os/Thread.h"
#include "base/os/Udp.h"
#include "base/rt/TripleBuffer.h"
#include "base/threads/ThreadMap.h"
#include "link/Players.h"

#include <atomic>
#include <string>

namespace prolink
{
struct LinkSettings
{
    std::string interface = "eth0"; // the network it is on
    std::string address;            // else this address (127.0.0.46 beside Deckbench's loopback decks)
    std::string broadcast;          // and this broadcast address (default: the interface's, 127.255.255.255 on lo)
    int number = 7;                 // the first number it tries
    std::string name = "rephrase";  // what the other devices list it as
};

// What the link thread is doing, for the screen.
struct LinkState
{
    enum class Phase : std::uint8_t
    {
        Off,       // not started, or no socket
        NoNetwork, // the interface has no address yet
        Listening, // the first 2 s
        On,        // announcing itself as `number`
        NoNumber,  // every number from 7 to 15 is taken
    };
    Phase phase = Phase::Off;
    int number = 0;
    Address address {};
};

struct LinkSnapshot
{
    Snapshot link;
    LinkState state;
};

class Link
{
public:
    explicit Link(LinkSettings settings);
    ~Link();
    Link(const Link&) = delete;
    Link& operator= (const Link&) = delete;

    base::Result<void> start(const base::threads::ThreadMap& map);
    void stop() noexcept;

    // The newest snapshot. UI thread only.
    const LinkSnapshot& read() const noexcept { return published_.read(); }

private:
    void run();
    bool resolve(double nowMs);
    void receive(base::os::UdpSocket& socket, std::uint16_t port, double nowMs);
    void announce(double nowMs);

    LinkSettings settings_;
    base::os::Event stop_;
    base::os::Thread thread_;
    base::rt::TripleBuffer<LinkSnapshot> published_;

    // The link thread's own.
    Players players_;
    LinkState state_;
    base::os::Ipv4 own_, broadcast_;
    Mac mac_ {};
    base::os::UdpSocket announceIn_, beatIn_, statusIn_, statusOwn_, out_;
    double resolvedMs_ = -1, triedMs_ = -1, lastKeepaliveMs_ = -1;
};
} // namespace prolink
