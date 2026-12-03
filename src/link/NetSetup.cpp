#include "link/NetSetup.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace prolink
{
namespace
{
constexpr double kCheckMs = 1000;     // the cable and the interface, once a second
constexpr double kProbationMs = 5000; // for a device to speak on the network of an address it found
constexpr double kDhcpTryMs = 1000;   // between two DHCP messages
constexpr double kProbeGapMs = 500;   // between two ARP probes
constexpr double kProbeEndMs = 1500;  // after the first probe, the address is free
constexpr double kRetryMs = 10000;    // after a failed step, and between renewals
constexpr int kDiscovers = 4, kRequests = 3, kProbes = 3, kCandidates = 10, kNaks = 2;
constexpr Address kLinkLocalMask {255, 255, 0, 0}, kLinkLocalBroadcast {169, 254, 255, 255};
constexpr std::uint8_t kCookie[] = {99, 130, 83, 99};

enum Option : std::uint8_t
{
    kPad = 0,
    kNetmask = 1,
    kBroadcast = 28,
    kRequested = 50,
    kLease = 51,
    kMessageType = 53,
    kServer = 54,
    kParameters = 55,
    kEnd = 255,
};

struct Text
{
    char s[16];
    explicit Text(Address a) noexcept { std::snprintf(s, sizeof s, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); }
};

bool empty(Address a) noexcept { return a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0; }

std::uint32_t get32(std::span<const std::uint8_t> p, std::size_t at) noexcept
{
    return std::uint32_t {p[at]} << 24 | std::uint32_t {p[at + 1]} << 16 | std::uint32_t {p[at + 2]} << 8 | p[at + 3];
}

Address getAddress(std::span<const std::uint8_t> p, std::size_t at) noexcept
{
    return {p[at], p[at + 1], p[at + 2], p[at + 3]};
}

Address broadcastOf(Address a, Address netmask) noexcept
{
    Address b;
    for (std::size_t i = 0; i < 4; ++i)
        b[i] = static_cast<std::uint8_t>(a[i] | ~netmask[i]);
    return b;
}
} // namespace

bool isLinkLocal(Address a) noexcept { return a[0] == 169 && a[1] == 254; }

Address linkLocalAddress(const Mac& mac, int attempt) noexcept
{
    if (attempt == 0 && mac[4] >= 1 && mac[4] <= 254)
        return {169, 254, mac[4], mac[5]};
    std::uint32_t h = 2166136261u; // FNV-1a
    for (const auto b : mac)
        h = (h ^ b) * 16777619u;
    for (int i = 0; i < 4; ++i)
        h = (h ^ static_cast<std::uint8_t>(attempt >> (8 * i))) * 16777619u;
    return {169, 254, static_cast<std::uint8_t>(1 + h % 254), static_cast<std::uint8_t>(h >> 8)};
}

bool sameNetwork(Address a, Address b, Address netmask) noexcept
{
    for (std::size_t i = 0; i < 4; ++i)
        if ((a[i] & netmask[i]) != (b[i] & netmask[i]))
            return false;
    return true;
}

namespace dhcp
{
std::array<std::uint8_t, kSize> make(Type type, std::uint32_t xid, const Mac& mac, Address client, Address requested,
                                     Address server) noexcept
{
    std::array<std::uint8_t, kSize> p {};
    p[0] = 1; // a request
    p[1] = 1; // Ethernet
    p[2] = 6;
    for (int i = 0; i < 4; ++i)
        p[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(xid >> (24 - 8 * i));
    if (empty(client))
        p[10] = 0x80; // answer by broadcast: it cannot take a unicast before it has the address
    std::memcpy(&p[12], client.data(), 4);
    std::memcpy(&p[28], mac.data(), 6);
    std::memcpy(&p[236], kCookie, 4);
    std::size_t at = 240;
    p[at++] = kMessageType;
    p[at++] = 1;
    p[at++] = type;
    if (! empty(requested))
    {
        p[at++] = kRequested;
        p[at++] = 4;
        std::memcpy(&p[at], requested.data(), 4);
        at += 4;
    }
    if (! empty(server))
    {
        p[at++] = kServer;
        p[at++] = 4;
        std::memcpy(&p[at], server.data(), 4);
        at += 4;
    }
    p[at++] = kParameters;
    p[at++] = 3;
    p[at++] = kNetmask;
    p[at++] = kBroadcast;
    p[at++] = kLease;
    p[at] = kEnd;
    return p;
}

std::optional<Reply> parse(std::span<const std::uint8_t> p, std::uint32_t xid, const Mac& mac) noexcept
{
    if (p.size() < 241 || p[0] != 2 || p[1] != 1 || p[2] != 6 || get32(p, 4) != xid ||
        std::memcmp(&p[28], mac.data(), 6) != 0 || std::memcmp(&p[236], kCookie, 4) != 0)
        return std::nullopt;
    Reply r;
    r.address = getAddress(p, 16);
    int type = 0;
    for (std::size_t at = 240; at < p.size();)
    {
        const std::uint8_t option = p[at++];
        if (option == kPad)
            continue;
        if (option == kEnd || at >= p.size())
            break;
        const std::size_t length = p[at++];
        if (at + length > p.size())
            return std::nullopt;
        if (option == kMessageType && length == 1)
            type = p[at];
        else if (length == 4 && option == kServer)
            r.server = getAddress(p, at);
        else if (length == 4 && option == kNetmask)
            r.netmask = getAddress(p, at);
        else if (length == 4 && option == kBroadcast)
            r.broadcast = getAddress(p, at);
        else if (length == 4 && option == kLease)
            r.leaseS = get32(p, at);
        at += length;
    }
    if (type != kOffer && type != kAck && type != kNak)
        return std::nullopt;
    r.type = static_cast<Type>(type);
    if (r.type != kNak && empty(r.address))
        return std::nullopt;
    return r;
}
} // namespace dhcp

namespace arp
{
std::array<std::uint8_t, kSize> make(const Mac& mac, Address sender, Address target) noexcept
{
    std::array<std::uint8_t, kSize> p {};
    p[1] = 1;    // Ethernet
    p[2] = 0x08; // IPv4
    p[4] = 6;
    p[5] = 4;
    p[7] = 1; // a request
    std::memcpy(&p[8], mac.data(), 6);
    std::memcpy(&p[14], sender.data(), 4);
    std::memcpy(&p[24], target.data(), 4);
    return p;
}

bool conflicts(std::span<const std::uint8_t> p, const Mac& mac, Address candidate) noexcept
{
    if (p.size() < kSize || p[0] != 0 || p[1] != 1 || p[2] != 0x08 || p[3] != 0 || p[4] != 6 || p[5] != 4)
        return false;
    if (std::memcmp(&p[8], mac.data(), 6) == 0) // its own
        return false;
    const auto sender = getAddress(p, 14), target = getAddress(p, 24);
    const bool request = p[6] == 0 && p[7] == 1;
    return sender == candidate || (request && empty(sender) && target == candidate);
}
} // namespace arp

NetSetup::NetSetup(NetPort& port, const Mac& mac, bool manage) noexcept : port_(port), mac_(mac), manage_(manage)
{
    std::uint32_t h = 2166136261u;
    for (const auto b : mac)
        h = (h ^ b) * 16777619u;
    xid_ = h;
}

void NetSetup::say(bool warn, const char* format, ...) noexcept
{
    char text[200];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    port_.log(warn, text);
}

void NetSetup::use(Address address, Address netmask, Address broadcast) noexcept
{
    if (empty(broadcast) && ! empty(address))
        broadcast = broadcastOf(address, netmask);
    if (address != address_ || netmask != netmask_ || broadcast != broadcast_)
        ++generation_; // the link reopens its sockets on what changed
    address_ = address;
    netmask_ = netmask;
    broadcast_ = broadcast;
}

void NetSetup::stop() noexcept
{
    if (dhcpOpen_)
        port_.dhcpClose();
    if (arpOpen_)
        port_.arpClose();
    dhcpOpen_ = arpOpen_ = false;
}

void NetSetup::follow()
{
    use(seen_.address, seen_.netmask, seen_.broadcast);
    state_ = cable_ == 0 ? State::NoCable : empty(address_) ? State::NoAddress : State::Ready;
}

void NetSetup::check(double now)
{
    checkedMs_ = now;
    const int cable = port_.cable();
    if (cable != cable_)
    {
        if (cable == 1)
            say(false, "NET the LINK port is connected");
        else if (cable == 0)
            say(false, "NET the LINK port is not connected");
        else
            say(false, "NET cannot tell whether the LINK port is connected: takes it as connected");
        cable_ = cable;
    }
    const auto info = port_.info();
    if (! info)
    {
        if (exists_ || step_ == Step::Start)
            say(true, "NET no network interface");
        exists_ = false;
        stop();
        step_ = Step::Missing;
        use({}, {}, {});
        state_ = State::NoAddress;
        return;
    }
    exists_ = true;
    seen_ = *info;
    if (! manage_)
    {
        follow();
        return;
    }
    if (cable_ == 0)
    {
        if (step_ != Step::Unplugged)
        {
            if (started_)
                say(false, "NET waits for the cable to set up again");
            stop();
            step_ = Step::Unplugged;
        }
        state_ = State::NoCable;
        return;
    }
    switch (step_)
    {
    case Step::Start:
    case Step::Missing:
    case Step::Unplugged:
        begin(now);
        break;
    case Step::Held:
    case Step::Probation:
        if (seen_.address != address_ || seen_.netmask != netmask_ ||
            (! empty(seen_.broadcast) && seen_.broadcast != broadcast_))
        {
            say(true, "NET the address changed to %s from outside", Text(seen_.address).s);
            stop();
            started_ = false; // as if it had just started
            begin(now);
        }
        break;
    case Step::Wait:
        if (now - stepMs_ >= kRetryMs)
            setUp(now);
        break;
    default:
        break;
    }
}

void NetSetup::begin(double now)
{
    const bool fresh = ! started_;
    started_ = true;
    attempt_ = 0;
    naks_ = 0;
    if (fresh && ! empty(seen_.address))
    {
        if (isLinkLocal(seen_.address))
        {
            say(false, "NET keeps the link-local address %s", Text(seen_.address).s);
            hold(seen_.address, seen_.netmask, seen_.broadcast, Kind::Found);
            lastLinkLocal_ = seen_.address;
            return;
        }
        say(false, "NET found %s: waits %.0f s for a device on its network", Text(seen_.address).s,
            kProbationMs / 1000);
        use(seen_.address, seen_.netmask, seen_.broadcast);
        state_ = State::Ready;
        step_ = Step::Probation;
        beganMs_ = now;
        return;
    }
    setUp(now);
}

void NetSetup::setUp(double now)
{
    stop();
    if (! port_.mayConfigure())
    {
        say(true, "NET may not change the address: follows the interface as it is");
        manage_ = false;
        step_ = Step::Follow;
        follow();
        return;
    }
    if (! seen_.up)
    {
        say(false, "NET brings the interface up");
        if (! port_.bringUp())
        {
            say(true, "NET could not bring the interface up");
            wait(now);
            return;
        }
    }
    if (! empty(seen_.address))
    {
        say(false, "NET clears %s", Text(seen_.address).s);
        if (! port_.clearAddress())
            say(true, "NET could not clear %s", Text(seen_.address).s);
        seen_.address = {};
    }
    use({}, {}, {});
    state_ = State::Addressing;
    ++xid_;
    if (port_.dhcpOpen())
    {
        dhcpOpen_ = true;
        say(false, "NET asks DHCP for an address");
        step_ = Step::Discover;
        sends_ = 0;
        stepMs_ = -1;
        dhcpTick(now);
    }
    else
    {
        say(true, "NET cannot ask DHCP: takes a link-local address");
        startLinkLocal(now);
    }
}

void NetSetup::dhcpTick(double now)
{
    std::array<std::uint8_t, 1500> buffer;
    for (int n; dhcpOpen_ && (n = port_.dhcpReceive(buffer)) >= 0;)
    {
        const auto r = dhcp::parse({buffer.data(), static_cast<std::size_t>(n)}, xid_, mac_);
        if (! r)
            continue;
        if (r->type == dhcp::kOffer && step_ == Step::Discover)
        {
            say(false, "NET DHCP offers %s from %s", Text(r->address).s, Text(r->server).s);
            offer_ = *r;
            step_ = Step::Request;
            sends_ = 0;
            stepMs_ = -1;
        }
        else if (r->type == dhcp::kAck && step_ == Step::Request)
        {
            bound(*r, now);
            return;
        }
        else if (r->type == dhcp::kNak && step_ == Step::Request)
        {
            say(true, "NET DHCP refused %s", Text(offer_.address).s);
            if (++naks_ >= kNaks)
            {
                port_.dhcpClose();
                dhcpOpen_ = false;
                startLinkLocal(now);
                return;
            }
            ++xid_;
            step_ = Step::Discover;
            sends_ = 0;
            stepMs_ = -1;
        }
    }
    if (stepMs_ >= 0 && now - stepMs_ < kDhcpTryMs)
        return;
    const bool discover = step_ == Step::Discover;
    if (sends_ >= (discover ? kDiscovers : kRequests))
    {
        say(false, discover ? "NET no DHCP server answered: takes a link-local address"
                            : "NET DHCP did not confirm: takes a link-local address");
        port_.dhcpClose();
        dhcpOpen_ = false;
        startLinkLocal(now);
        return;
    }
    const auto p = discover ? dhcp::make(dhcp::kDiscover, xid_, mac_, {}, {}, {})
                            : dhcp::make(dhcp::kRequest, xid_, mac_, {}, offer_.address, offer_.server);
    if (! port_.dhcpSend(p))
        say(true, "NET could not send a DHCP message");
    ++sends_;
    stepMs_ = now;
}

void NetSetup::bound(const dhcp::Reply& r, double now)
{
    port_.dhcpClose();
    dhcpOpen_ = false;
    const Address netmask = empty(r.netmask) ? Address {255, 255, 255, 0} : r.netmask;
    const Address broadcast = empty(r.broadcast) ? broadcastOf(r.address, netmask) : r.broadcast;
    if (! port_.setAddress(r.address, netmask, broadcast))
    {
        say(true, "NET could not set %s", Text(r.address).s);
        wait(now);
        return;
    }
    say(false, "NET DHCP gave %s, netmask %s, broadcast %s, for %u s", Text(r.address).s, Text(netmask).s,
        Text(broadcast).s, r.leaseS);
    offer_ = r;
    if (r.leaseS == dhcp::kForever || r.leaseS == 0)
        leaseEndMs_ = renewMs_ = -1;
    else
    {
        leaseEndMs_ = now + 1000.0 * r.leaseS;
        renewMs_ = now + 500.0 * r.leaseS;
    }
    hold(r.address, netmask, broadcast, Kind::Dhcp);
}

void NetSetup::startLinkLocal(double now)
{
    candidate_ = attempt_ == 0 && ! empty(lastLinkLocal_) ? lastLinkLocal_ : linkLocalAddress(mac_, attempt_);
    state_ = State::Addressing;
    if (! arpOpen_ && port_.arpOpen())
        arpOpen_ = true;
    if (! arpOpen_)
    {
        say(true, "NET cannot probe %s", Text(candidate_).s);
        wait(now);
        return;
    }
    say(false, "NET probes %s", Text(candidate_).s);
    step_ = Step::Probe;
    sends_ = 0;
    beganMs_ = now;
    stepMs_ = -1;
    probeTick(now);
}

void NetSetup::probeTick(double now)
{
    std::array<std::uint8_t, 1500> buffer;
    for (int n; (n = port_.arpReceive(buffer)) >= 0;)
        if (arp::conflicts({buffer.data(), static_cast<std::size_t>(n)}, mac_, candidate_))
        {
            say(false, "NET %s is taken", Text(candidate_).s);
            if (++attempt_ >= kCandidates)
            {
                say(true, "NET found no free link-local address in %d tries", kCandidates);
                wait(now);
                return;
            }
            startLinkLocal(now);
            return;
        }
    if (sends_ < kProbes && (stepMs_ < 0 || now - stepMs_ >= kProbeGapMs))
    {
        if (! port_.arpSend(arp::make(mac_, {}, candidate_)))
        {
            say(true, "NET could not send an ARP probe");
            wait(now);
            return;
        }
        ++sends_;
        stepMs_ = now;
    }
    if (sends_ >= kProbes && now - beganMs_ >= kProbeEndMs)
        assign(now);
}

void NetSetup::assign(double now)
{
    if (! port_.setAddress(candidate_, kLinkLocalMask, kLinkLocalBroadcast))
    {
        say(true, "NET could not set %s", Text(candidate_).s);
        wait(now);
        return;
    }
    if (arpOpen_)
    {
        const auto p = arp::make(mac_, candidate_, candidate_);
        (void) port_.arpSend(p);
        (void) port_.arpSend(p);
        port_.arpClose();
        arpOpen_ = false;
    }
    say(false, "NET takes the link-local address %s", Text(candidate_).s);
    lastLinkLocal_ = candidate_;
    hold(candidate_, kLinkLocalMask, kLinkLocalBroadcast, Kind::LinkLocal);
}

void NetSetup::hold(Address address, Address netmask, Address broadcast, Kind kind)
{
    use(address, netmask, broadcast);
    seen_.address = address;
    kind_ = kind;
    step_ = Step::Held;
    state_ = State::Ready;
}

void NetSetup::wait(double now)
{
    stop();
    step_ = Step::Wait;
    stepMs_ = now;
    state_ = State::NoAddress;
    use({}, {}, {});
    say(false, "NET tries again in %.0f s", kRetryMs / 1000);
}

void NetSetup::renewTick(double now)
{
    if (leaseEndMs_ >= 0 && now >= leaseEndMs_)
    {
        say(true, "NET the DHCP lease of %s ran out", Text(address_).s);
        seen_.address = address_;
        setUp(now);
        return;
    }
    if (dhcpOpen_)
    {
        std::array<std::uint8_t, 1500> buffer;
        for (int n; (n = port_.dhcpReceive(buffer)) >= 0;)
        {
            const auto r = dhcp::parse({buffer.data(), static_cast<std::size_t>(n)}, xid_, mac_);
            if (r && r->type == dhcp::kAck && r->address == address_)
            {
                port_.dhcpClose();
                dhcpOpen_ = false;
                say(false, "NET DHCP renewed %s for %u s", Text(address_).s, r->leaseS);
                if (r->leaseS == dhcp::kForever || r->leaseS == 0)
                    leaseEndMs_ = renewMs_ = -1;
                else
                {
                    leaseEndMs_ = now + 1000.0 * r->leaseS;
                    renewMs_ = now + 500.0 * r->leaseS;
                }
                return;
            }
            if (r && r->type == dhcp::kNak)
            {
                say(true, "NET DHCP took %s back", Text(address_).s);
                seen_.address = address_;
                setUp(now);
                return;
            }
        }
    }
    if (renewMs_ < 0 || now < renewMs_)
        return;
    if (! dhcpOpen_ && port_.dhcpOpen())
        dhcpOpen_ = true;
    ++xid_;
    if (dhcpOpen_)
    {
        say(false, "NET asks DHCP to renew %s", Text(address_).s);
        (void) port_.dhcpSend(dhcp::make(dhcp::kRequest, xid_, mac_, address_, {}, {}));
    }
    renewMs_ = now + kRetryMs;
}

void NetSetup::tick(double now, double peerMs, Address peer)
{
    if (checkedMs_ < 0 || now - checkedMs_ >= kCheckMs)
        check(now);
    if (! manage_)
        return;
    switch (step_)
    {
    case Step::Probation:
        if (peerMs >= beganMs_)
        {
            say(false, "NET %s speaks on the network of %s: keeps it", Text(peer).s, Text(address_).s);
            hold(address_, netmask_, broadcast_, Kind::Found);
        }
        else if (now - beganMs_ >= kProbationMs)
        {
            say(false, "NET no device on the network of %s: sets up", Text(address_).s);
            setUp(now);
        }
        break;
    case Step::Discover:
    case Step::Request:
        dhcpTick(now);
        break;
    case Step::Probe:
        probeTick(now);
        break;
    case Step::Held:
        if (kind_ == Kind::Dhcp)
            renewTick(now);
        break;
    default:
        break;
    }
}
} // namespace prolink
