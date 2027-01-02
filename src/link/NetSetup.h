// The LINK port's address, set up by Rephrase itself. The unit's own app does it as it runs, so Rephrase finds eth0 in
// whatever state it left it: no address, the unit's boot address, or a good 169.254 address. And nothing at all when
// Rephrase starts before the unit's app.
//
// What it does, on the link thread (never the audio thread):
// - It checks the LINK port once a second. On a DJS-1000 that port sits behind an Ethernet switch, and the kernel's
//   carrier does not follow it: the switch's own link bit does (base/os/Net.h). Elsewhere it reads the carrier.
// - With the cable in, it keeps a 169.254 address eth0 already has. Another address gets 5 s: if a device speaks from
//   its network it is kept, else it is replaced.
// - To set up, it clears eth0's address, asks DHCP for one for about 4 s, and failing that takes a link-local
//   address made from the MAC (169.254.x.y, x.y the MAC's last two bytes when they fit), after an ARP probe. A DHCP
//   lease is renewed at half its time.
// - When the cable is pulled and put back, it sets up again. A link-local address it had is tried first.
// - When it may not change the address (not root, or an emulator), it follows eth0 as it is.
//
// NetSetup is plain code: what it needs of the system goes through NetPort, which the tests fake
// (tests/net_test.cpp). It logs every step.
#pragma once

#include "link/Packets.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace prolink
{
// What the set-up needs of the system.
class NetPort
{
public:
    struct Info
    {
        bool up = false;
        Address address{}, netmask{}, broadcast{};
    };

    virtual ~NetPort() = default;
    virtual int cable() = 0;                // the LINK port: 1 connected, 0 not, -1 cannot tell
    virtual std::optional<Info> info() = 0; // nothing while there is no such interface
    virtual bool mayConfigure() = 0;        // false when the address cannot be changed
    virtual bool bringUp() = 0;
    virtual bool setAddress(Address address, Address netmask, Address broadcast) = 0;
    virtual bool clearAddress() = 0;
    virtual bool dhcpOpen() = 0;
    virtual void dhcpClose() = 0;
    virtual bool dhcpSend(std::span<const std::uint8_t> packet) = 0;
    virtual int dhcpReceive(std::span<std::uint8_t> buffer) = 0; // its size, -1 when none is waiting
    virtual bool arpOpen() = 0;
    virtual void arpClose() = 0;
    virtual bool arpSend(std::span<const std::uint8_t> packet) = 0;
    virtual int arpReceive(std::span<std::uint8_t> buffer) = 0;
    virtual void log(bool warn, const char* text) = 0;
};

bool isLinkLocal(Address a) noexcept;
// The link-local address to try: the first from the MAC's last two bytes, the next ones from a hash of the MAC.
// Always within 169.254.1.0 to 169.254.254.255.
Address linkLocalAddress(const Mac& mac, int attempt) noexcept;
bool sameNetwork(Address a, Address b, Address netmask) noexcept;

namespace dhcp
{
enum Type : std::uint8_t
{
    kDiscover = 1,
    kOffer = 2,
    kRequest = 3,
    kAck = 5,
    kNak = 6,
};

inline constexpr std::size_t kSize = 300;
inline constexpr std::uint16_t kServerPort = 67, kClientPort = 68;
inline constexpr std::uint32_t kForever = 0xffffffff;

struct Reply
{
    Type type = kOffer;
    Address address{}, server{}, netmask{}, broadcast{};
    std::uint32_t leaseS = 0;
};

// A client's message. `client` is its own address when it renews, `requested` and `server` what it asks for.
std::array<std::uint8_t, kSize> make(Type type, std::uint32_t xid, const Mac& mac, Address client, Address requested,
                                     Address server) noexcept;
// A server's answer to `xid` for `mac`, or nothing.
std::optional<Reply> parse(std::span<const std::uint8_t> p, std::uint32_t xid, const Mac& mac) noexcept;
} // namespace dhcp

namespace arp
{
inline constexpr std::size_t kSize = 28;
// An ARP request over Ethernet: a probe when `sender` is 0.0.0.0, an announcement when it is `target`.
std::array<std::uint8_t, kSize> make(const Mac& mac, Address sender, Address target) noexcept;
// Whether another machine uses `candidate`, or probes for it too.
bool conflicts(std::span<const std::uint8_t> p, const Mac& mac, Address candidate) noexcept;
} // namespace arp

class NetSetup
{
public:
    enum class State : std::uint8_t
    {
        NoCable,    // the LINK port is not connected
        Addressing, // getting an address
        Ready,      // address() is the one to use
        NoAddress,  // none, and none coming
    };

    // `manage`: false follows the interface as it is and changes nothing.
    NetSetup(NetPort& port, const Mac& mac, bool manage) noexcept;

    // Every pass of the link thread. `peerMs`: when a device last spoke from the address's network (< 0: never), and
    // `peer` its address.
    void tick(double nowMs, double peerMs, Address peer = {});

    State state() const noexcept { return state_; }
    // Ready on an address it found, which it drops unless a device speaks on its network soon.
    bool onTrial() const noexcept { return step_ == Step::Probation; }
    Address address() const noexcept { return address_; }
    Address netmask() const noexcept { return netmask_; }
    Address broadcast() const noexcept { return broadcast_; }
    // Moves on whenever address() changes.
    unsigned generation() const noexcept { return generation_; }

private:
    enum class Step : std::uint8_t
    {
        Start,     // nothing done yet
        Missing,   // no such interface
        Unplugged, // waits for the cable
        Probation, // an address it found, waiting for a device on its network
        Discover,  // DHCP
        Request,
        Probe,  // ARP probes for a link-local address
        Held,   // has its address
        Wait,   // a step failed: tries again later
        Follow, // may not change anything
    };
    enum class Kind : std::uint8_t
    {
        Found,
        Dhcp,
        LinkLocal,
    };

    void check(double now);
    void follow();
    void begin(double now);
    void setUp(double now);
    void startLinkLocal(double now);
    void dhcpTick(double now);
    void probeTick(double now);
    void renewTick(double now);
    void bound(const dhcp::Reply& r, double now);
    void assign(double now);
    void hold(Address address, Address netmask, Address broadcast, Kind kind);
    void use(Address address, Address netmask, Address broadcast) noexcept;
    void wait(double now);
    void stop() noexcept;
    void say(bool warn, const char* format, ...) noexcept __attribute__((format(printf, 3, 4)));

    NetPort& port_;
    Mac mac_;
    bool manage_;
    Step step_ = Step::Start;
    Kind kind_ = Kind::Found;
    State state_ = State::NoAddress;
    bool started_ = false, dhcpOpen_ = false, arpOpen_ = false;
    int cable_ = 2; // not read yet
    NetPort::Info seen_{};
    bool exists_ = false;
    Address address_{}, netmask_{}, broadcast_{};
    unsigned generation_ = 0;
    double checkedMs_ = -1, stepMs_ = -1, beganMs_ = -1;
    int sends_ = 0, naks_ = 0, attempt_ = 0;
    std::uint32_t xid_ = 0;
    dhcp::Reply offer_{};
    Address candidate_{}, lastLinkLocal_{};
    double leaseEndMs_ = -1, renewMs_ = -1;
};
} // namespace prolink
