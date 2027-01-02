// Host tests of the network set-up (link/NetSetup.h, scripts/host-tests.sh): the link-local address from the MAC,
// the DHCP and ARP packets, and the set-up's steps against a fake system.
#include "link/NetSetup.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using prolink::Address;
using prolink::Mac;
using prolink::NetSetup;
using Bytes = std::vector<std::uint8_t>;
using State = NetSetup::State;

constexpr Mac kMac{0xc8, 0x3d, 0xfc, 0x0a, 0x12, 0x34};
constexpr Mac kOther{0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
constexpr Address kServer{192, 168, 1, 1}, kLeased{192, 168, 1, 50};

// What a DHCP server answers to the client's packet `p`.
Bytes answer(const std::uint8_t* p, std::uint8_t type, std::uint32_t lease)
{
    Bytes r(300);
    r[0] = 2;
    r[1] = 1;
    r[2] = 6;
    std::memcpy(&r[4], p + 4, 4); // xid
    if (type != prolink::dhcp::kNak)
        std::memcpy(&r[16], kLeased.data(), 4);
    std::memcpy(&r[28], p + 28, 6);
    const std::uint8_t tail[] = {99,
                                 130,
                                 83,
                                 99,
                                 53,
                                 1,
                                 type,
                                 54,
                                 4,
                                 192,
                                 168,
                                 1,
                                 1,
                                 1,
                                 4,
                                 255,
                                 255,
                                 255,
                                 0,
                                 51,
                                 4,
                                 static_cast<std::uint8_t>(lease >> 24),
                                 static_cast<std::uint8_t>(lease >> 16),
                                 static_cast<std::uint8_t>(lease >> 8),
                                 static_cast<std::uint8_t>(lease),
                                 255};
    std::memcpy(&r[236], tail, sizeof tail);
    return r;
}

class FakePort final : public prolink::NetPort
{
public:
    int cableIs = 1;
    bool exists = true, may = true, server = false, nak = false;
    std::uint32_t lease = 3600;
    Info is{true, {}, {}, {}};
    int sets = 0, clears = 0, discovers = 0, requests = 0, probes = 0, announcements = 0;
    Address taken{}; // a machine that answers ARP for this address
    std::deque<Bytes> dhcpIn, arpIn;
    std::vector<std::string> lines;
    bool dhcpIsOpen = false, arpIsOpen = false;
    bool upFails = false, arpOpenFails = false, arpSendFails = false;

    int cable() override { return cableIs; }
    std::optional<Info> info() override
    {
        if (! exists)
            return std::nullopt;
        return is;
    }
    bool mayConfigure() override { return may; }
    bool bringUp() override
    {
        if (upFails)
            return false;
        is.up = true;
        return true;
    }
    bool setAddress(Address a, Address m, Address b) override
    {
        ++sets;
        is.address = a;
        is.netmask = m;
        is.broadcast = b;
        return true;
    }
    bool clearAddress() override
    {
        ++clears;
        is.address = is.netmask = is.broadcast = {};
        return true;
    }
    bool dhcpOpen() override { return dhcpIsOpen = true; }
    void dhcpClose() override { dhcpIsOpen = false; }
    bool dhcpSend(std::span<const std::uint8_t> p) override
    {
        const std::uint8_t type = p[242];
        if (type == prolink::dhcp::kDiscover)
            ++discovers;
        else
            ++requests;
        if (server)
            dhcpIn.push_back(answer(p.data(),
                                    type == prolink::dhcp::kDiscover ? prolink::dhcp::kOffer
                                    : nak                            ? prolink::dhcp::kNak
                                                                     : prolink::dhcp::kAck,
                                    lease));
        return true;
    }
    int dhcpReceive(std::span<std::uint8_t> buffer) override { return pop(dhcpIn, buffer); }
    bool arpOpen() override { return arpIsOpen = ! arpOpenFails; }
    void arpClose() override { arpIsOpen = false; }
    bool arpSend(std::span<const std::uint8_t> p) override
    {
        if (arpSendFails)
            return false;
        Address sender, target;
        std::memcpy(sender.data(), &p[14], 4);
        std::memcpy(target.data(), &p[24], 4);
        if (sender == Address{})
            ++probes;
        else
            ++announcements;
        if (target == taken && sender == Address{})
        {
            const auto reply = prolink::arp::make(kOther, taken, target);
            arpIn.emplace_back(reply.begin(), reply.end());
        }
        return true;
    }
    int arpReceive(std::span<std::uint8_t> buffer) override { return pop(arpIn, buffer); }
    void log(bool, const char* text) override { lines.emplace_back(text); }

private:
    static int pop(std::deque<Bytes>& q, std::span<std::uint8_t> buffer)
    {
        if (q.empty())
            return -1;
        const auto b = q.front();
        q.pop_front();
        std::memcpy(buffer.data(), b.data(), b.size());
        return static_cast<int>(b.size());
    }
};

// Runs the set-up from `from` to `to` ms in the link thread's 100 ms steps.
double run(NetSetup& s, double from, double to, double peerMs = -1)
{
    for (double t = from; t <= to; t += 100)
        s.tick(t, peerMs);
    return to;
}

void testAddressFromMac()
{
    CHECK((prolink::linkLocalAddress(kMac, 0) == Address{169, 254, 0x12, 0x34}));
    Mac zero = kMac;
    zero[4] = 0;
    for (int attempt = 0; attempt < 50; ++attempt)
    {
        const auto a = prolink::linkLocalAddress(zero, attempt);
        CHECK(a[0] == 169 && a[1] == 254 && a[2] >= 1 && a[2] <= 254);
    }
    CHECK(prolink::linkLocalAddress(kMac, 1) != prolink::linkLocalAddress(kMac, 2));
    CHECK(prolink::isLinkLocal({169, 254, 3, 4}) && ! prolink::isLinkLocal({192, 168, 0, 1}));
    CHECK(prolink::sameNetwork({169, 254, 1, 2}, {169, 254, 200, 9}, {255, 255, 0, 0}));
    CHECK(! prolink::sameNetwork({192, 168, 1, 2}, {192, 168, 2, 2}, {255, 255, 255, 0}));
}

void testPackets()
{
    const auto d = prolink::dhcp::make(prolink::dhcp::kDiscover, 0x01020304, kMac, {}, {}, {});
    CHECK(d[0] == 1 && d[4] == 1 && d[7] == 4 && d[10] == 0x80);
    CHECK(std::memcmp(&d[28], kMac.data(), 6) == 0);
    CHECK(d[240] == 53 && d[242] == prolink::dhcp::kDiscover);
    const auto offer = answer(d.data(), prolink::dhcp::kOffer, 600);
    const auto r = prolink::dhcp::parse(offer, 0x01020304, kMac);
    CHECK(r && r->type == prolink::dhcp::kOffer && r->address == kLeased && r->server == kServer);
    CHECK(r && (r->netmask == Address{255, 255, 255, 0}) && r->leaseS == 600);
    CHECK(! prolink::dhcp::parse(offer, 0x01020305, kMac)); // another client's
    CHECK(! prolink::dhcp::parse(offer, 0x01020304, kOther));
    const auto req = prolink::dhcp::make(prolink::dhcp::kRequest, 7, kMac, {}, kLeased, kServer);
    CHECK(req[243] == 50 && req[249] == 54);

    const Address candidate{169, 254, 18, 52};
    const auto probe = prolink::arp::make(kMac, {}, candidate);
    CHECK(! prolink::arp::conflicts(probe, kMac, candidate)); // its own
    CHECK(prolink::arp::conflicts(prolink::arp::make(kOther, {}, candidate), kMac, candidate));
    CHECK(prolink::arp::conflicts(prolink::arp::make(kOther, candidate, {169, 254, 1, 1}), kMac, candidate));
    CHECK(! prolink::arp::conflicts(prolink::arp::make(kOther, {169, 254, 1, 1}, candidate), kMac, candidate));
}

void testKeepsLinkLocal()
{
    FakePort port;
    port.is.address = {169, 254, 7, 9};
    port.is.netmask = {255, 255, 0, 0};
    NetSetup s(port, kMac, true);
    run(s, 0, 10000);
    CHECK(s.state() == State::Ready);
    CHECK((s.address() == Address{169, 254, 7, 9}));
    CHECK((s.broadcast() == Address{169, 254, 255, 255}));
    CHECK(port.sets == 0 && port.clears == 0 && port.discovers == 0);
}

void testNoAddressTakesLinkLocal()
{
    FakePort port;
    port.is.up = false;
    NetSetup s(port, kMac, true);
    s.tick(0, -1);
    CHECK(s.state() == State::Addressing);
    CHECK(port.is.up);
    run(s, 100, 3900);
    CHECK(s.state() == State::Addressing && port.discovers == 4);
    run(s, 4000, 7000);
    CHECK(port.probes == 3 && port.announcements == 2);
    CHECK(s.state() == State::Ready);
    CHECK((s.address() == Address{169, 254, 0x12, 0x34}));
    CHECK((port.is.netmask == Address{255, 255, 0, 0}) && (port.is.broadcast == Address{169, 254, 255, 255}));
    CHECK(! port.dhcpIsOpen && ! port.arpIsOpen);
}

void testDhcp()
{
    FakePort port;
    port.server = true;
    port.lease = 60;
    NetSetup s(port, kMac, true);
    run(s, 0, 1000);
    CHECK(s.state() == State::Ready && s.address() == kLeased);
    CHECK((s.broadcast() == Address{192, 168, 1, 255}));
    CHECK(port.discovers == 1 && port.requests == 1 && port.probes == 0);
    const unsigned generation = s.generation();
    run(s, 1100, 32000); // renews at half the lease
    CHECK(port.requests == 2 && s.address() == kLeased && s.generation() == generation);
    port.server = false;
    run(s, 32100, 99000); // no renewal: the lease runs out and it sets up again
    CHECK(port.clears == 1);
    CHECK(s.state() == State::Ready && (s.address() == Address{169, 254, 0x12, 0x34}));
}

void testFoundAddress()
{
    {
        FakePort port;
        port.is.address = {192, 168, 0, 10};
        port.is.netmask = {255, 255, 255, 0};
        NetSetup s(port, kMac, true);
        run(s, 0, 2000);
        CHECK(s.state() == State::Ready && (s.address() == Address{192, 168, 0, 10}) && s.onTrial());
        run(s, 2100, 3000, 2500); // a device spoke on its network
        CHECK(! s.onTrial());
        run(s, 3100, 20000, 2500);
        CHECK(s.state() == State::Ready && (s.address() == Address{192, 168, 0, 10}) && port.clears == 0);
    }
    {
        FakePort port;
        port.is.address = {192, 168, 0, 10};
        port.is.netmask = {255, 255, 255, 0};
        NetSetup s(port, kMac, true);
        run(s, 0, 4900);
        CHECK(port.clears == 0 && s.onTrial());
        run(s, 5000, 12000);
        CHECK(port.clears == 1 && ! s.onTrial() && s.state() == State::Ready && prolink::isLinkLocal(s.address()));
    }
}

void testConflict()
{
    FakePort port;
    port.taken = prolink::linkLocalAddress(kMac, 0);
    NetSetup s(port, kMac, true);
    run(s, 0, 10000);
    CHECK(s.state() == State::Ready && s.address() == prolink::linkLocalAddress(kMac, 1));
}

void testCable()
{
    FakePort port;
    port.cableIs = 0;
    NetSetup s(port, kMac, true);
    run(s, 0, 3000);
    CHECK(s.state() == State::NoCable && port.discovers == 0);
    port.cableIs = 1;
    run(s, 3100, 12000);
    CHECK(s.state() == State::Ready && (s.address() == Address{169, 254, 0x12, 0x34}));
    const int discovers = port.discovers;
    port.cableIs = 0;
    run(s, 12100, 14000);
    CHECK(s.state() == State::NoCable);
    // And back: it sets up again, with the address it had first.
    port.cableIs = 1;
    run(s, 14100, 15000);
    CHECK(s.state() == State::Addressing && port.clears == 1);
    run(s, 15100, 24000);
    CHECK(port.discovers == discovers + 4);
    CHECK(s.state() == State::Ready && (s.address() == Address{169, 254, 0x12, 0x34}));
}

void testCableUnknown()
{
    FakePort port;
    port.cableIs = -1;
    NetSetup s(port, kMac, true);
    run(s, 0, 10000);
    CHECK(s.state() == State::Ready && prolink::isLinkLocal(s.address()));
}

void testFollows()
{
    {
        FakePort port;
        port.may = false;
        port.is.address = {172, 20, 1, 2};
        port.is.netmask = {255, 255, 240, 0};
        NetSetup s(port, kMac, true);
        run(s, 0, 20000);
        CHECK(s.state() == State::Ready && (s.address() == Address{172, 20, 1, 2}));
        CHECK(port.clears == 0 && port.sets == 0 && port.discovers == 0);
    }
    {
        FakePort port;
        NetSetup s(port, kMac, false);
        run(s, 0, 5000);
        CHECK(s.state() == State::NoAddress && port.discovers == 0);
        port.is.address = {169, 254, 1, 1};
        run(s, 5100, 7000);
        CHECK(s.state() == State::Ready && (s.address() == Address{169, 254, 1, 1}));
        port.exists = false;
        run(s, 7100, 9000);
        CHECK(s.state() == State::NoAddress);
    }
}
// A failed step (the interface will not come up, ARP cannot open or send) waits and tries again, and never takes an
// address unchecked.
void testRetries()
{
    {
        FakePort port;
        port.is.up = false;
        port.upFails = true;
        NetSetup s(port, kMac, true);
        run(s, 0, 2000);
        CHECK(s.state() == State::NoAddress && port.discovers == 0);
        port.upFails = false;
        run(s, 2100, 19000);
        CHECK(s.state() == State::Ready && port.is.up);
    }
    for (int what = 0; what < 2; ++what)
    {
        FakePort port;
        (what == 0 ? port.arpOpenFails : port.arpSendFails) = true;
        NetSetup s(port, kMac, true);
        run(s, 0, 9000);
        CHECK(s.state() != State::Ready && port.sets == 0 && port.probes == 0);
        port.arpOpenFails = port.arpSendFails = false;
        run(s, 9100, 30000);
        CHECK(s.state() == State::Ready && port.probes == 3);
    }
}

// A held address whose netmask changes from outside is looked at again as found (a link-local address is kept as
// it now is), and the link sees a new generation.
void testHeldMaskChange()
{
    FakePort port;
    NetSetup s(port, kMac, true);
    run(s, 0, 7000);
    CHECK(s.state() == State::Ready);
    const auto before = s.generation();
    port.is.netmask = {255, 255, 255, 0};
    run(s, 7100, 10000);
    CHECK(s.generation() != before);
    CHECK(s.state() == State::Ready && (s.address() == Address{169, 254, 0x12, 0x34}));
}
} // namespace

int main()
{
    testAddressFromMac();
    testPackets();
    testKeepsLinkLocal();
    testNoAddressTakesLinkLocal();
    testDhcp();
    testFoundAddress();
    testConflict();
    testCable();
    testCableUnknown();
    testFollows();
    testRetries();
    testHeldMaskChange();
    if (failures != 0)
    {
        std::printf("net_test: %d failed\n", failures);
        return 1;
    }
    std::printf("net_test: all passed\n");
    return 0;
}
