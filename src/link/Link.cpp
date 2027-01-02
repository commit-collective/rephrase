#include "link/Link.h"

#include "base/Log.h"
#include "base/os/Net.h"
#include "base/os/Time.h"
#include "base/threads/Spawn.h"

#include <array>
#include <cerrno>
#include <cstring>

namespace prolink
{
namespace
{
constexpr double kListenMs = 2000, kKeepaliveMs = 1500, kRetryMs = 2000;
constexpr int kLastNumber = 15;
constexpr std::int64_t kWaitNs = 100'000'000; // housekeeping at least every 100 ms

enum Tag : std::uint64_t
{
    kStop,
    kAnnounce,
    kBeat,
    kStatus,
    kStatusOwn,
};

double nowMs() noexcept
{
    return static_cast<double>(base::os::monotonicNs()) / 1e6;
}

base::os::UdpSocket listen(base::os::Ipv4 address, std::uint16_t port)
{
    auto s = base::os::UdpSocket::open(address, port, true, false);
    if (! s)
    {
        APP_LOG_WARN("link", "%s (%s)", s.error().message.c_str(), s.error().detail.c_str());
        return {};
    }
    return std::move(s.value());
}

base::os::Ipv4 ipv4(Address a) noexcept
{
    return {a};
}

// The system under NetSetup: base/os on the link's interface.
class SystemPort final : public NetPort
{
public:
    SystemPort(std::string name, bool switchPort) : name_(std::move(name)), switch_(switchPort) {}

    int cable() override
    {
        if (switch_)
        {
            int error = 0;
            const int link = base::os::switchLink(name_, error);
            if (link >= 0)
            {
                source(1, "NET reads the cable from the switch's link bit");
                return link;
            }
            if (error != EINVAL) // EINVAL: the interface is down. Other errors: not the DJS-1000's driver
            {
                APP_LOG_WARN("link", "NET the switch's link bit cannot be read (%s): reads the carrier",
                             std::strerror(error));
                switch_ = false;
            }
        }
        source(2, "NET reads the cable from the kernel's carrier");
        return base::os::carrier(name_);
    }

    std::optional<Info> info() override
    {
        const auto s = base::os::interfaceState(name_);
        if (! s)
            return std::nullopt;
        return Info{s->up, s->address.b, s->netmask.b, s->broadcast.b};
    }

    bool mayConfigure() override { return report(base::os::mayConfigure(name_)); }
    bool bringUp() override { return report(base::os::bringUp(name_)); }
    bool clearAddress() override { return report(base::os::clearAddress(name_)); }

    bool setAddress(Address address, Address netmask, Address broadcast) override
    {
        return report(base::os::setAddress(name_, ipv4(address), ipv4(netmask), ipv4(broadcast)));
    }

    bool dhcpOpen() override
    {
        auto s = base::os::UdpSocket::open({}, dhcp::kClientPort, true, true);
        if (! s)
            return report(base::Result<void>::failure(s.error().message, s.error().detail));
        if (! s.value().bindToDevice(name_))
            return report(base::Result<void>::failure("Cannot bind the DHCP socket", std::strerror(errno)));
        dhcp_ = std::move(s.value());
        return true;
    }

    void dhcpClose() override { dhcp_ = {}; }

    bool dhcpSend(std::span<const std::uint8_t> packet) override
    {
        return dhcp_.send(packet, {{255, 255, 255, 255}}, dhcp::kServerPort);
    }

    int dhcpReceive(std::span<std::uint8_t> buffer) override
    {
        base::os::Ipv4 from;
        std::uint16_t port = 0;
        for (;;)
        {
            const int n = dhcp_.receive(buffer, from, port);
            if (n < 0 || port == dhcp::kServerPort)
                return n;
        }
    }

    bool arpOpen() override
    {
        auto s = base::os::ArpSocket::open(name_);
        if (! s)
            return report(base::Result<void>::failure(s.error().message, s.error().detail));
        arp_ = std::move(s.value());
        return true;
    }

    void arpClose() override { arp_ = {}; }
    bool arpSend(std::span<const std::uint8_t> packet) override { return arp_.send(packet); }
    int arpReceive(std::span<std::uint8_t> buffer) override { return arp_.receive(buffer); }

    void log(bool warn, const char* text) override
    {
        if (warn)
            APP_LOG_WARN("link", "%s", text);
        else
            APP_LOG_INFO("link", "%s", text);
    }

private:
    void source(int which, const char* text)
    {
        if (source_ != which)
            APP_LOG_INFO("link", "%s", text);
        source_ = which;
    }

    bool report(const base::Result<void>& r)
    {
        if (! r)
            APP_LOG_WARN("link", "NET %s (%s)", r.error().message.c_str(), r.error().detail.c_str());
        return static_cast<bool>(r);
    }

    std::string name_;
    bool switch_;
    int source_ = 0;
    base::os::UdpSocket dhcp_;
    base::os::ArpSocket arp_;
};
} // namespace

Link::Link(LinkSettings settings) : settings_(std::move(settings)) {}

Link::~Link()
{
    stop();
}

base::Result<void> Link::start(const base::threads::ThreadMap& map)
{
    announceIn_ = listen({}, kAnnouncePort);
    beatIn_ = listen({}, kBeatPort);
    statusIn_ = listen({}, kStatusPort);
    if (! announceIn_.valid() && ! beatIn_.valid() && ! statusIn_.valid())
        return base::Result<void>::failure("No Pro DJ Link", "none of its ports could be had");
    auto t = base::threads::spawn(map, base::threads::Role::Link, [this] { run(); }, "link");
    if (! t)
        return base::Result<void>::failure(t.error().message, t.error().detail);
    thread_ = std::move(t.value());
    if (auto titles = titles_.start(map); ! titles)
        APP_LOG_WARN("link", "TITLES unavailable: %s", titles.error().message.c_str());
    return {};
}

void Link::stop() noexcept
{
    titles_.stop();
    if (! thread_.joinable())
        return;
    stop_.signal();
    thread_.join();
}

bool Link::openOn(base::os::Ipv4 address, base::os::Ipv4 broadcast, base::os::Ipv4 netmask)
{
    if (broadcast.empty())
        broadcast = {{255, 255, 255, 255}};
    auto out = base::os::UdpSocket::open(address, 0, false, true);
    if (! out)
    {
        APP_LOG_WARN("link", "%s (%s)", out.error().message.c_str(), out.error().detail.c_str());
        return false;
    }
    out_ = std::move(out.value());
    // A player sends its status to the address of a device that announces itself. A socket of its own there gets it
    // even when other programs listen on the port too.
    statusOwn_ = listen(address, kStatusPort);
    if (statusOwn_.valid())
        (void)poller_.add(statusOwn_.nativeHandle(), base::os::kReadable, kStatusOwn);
    own_ = address;
    broadcast_ = broadcast;
    netmask_ = netmask;
    if (const auto s = base::os::interfaceState(settings_.interface))
        mac_ = s->mac;
    return true;
}

void Link::closeOwn() noexcept
{
    if (statusOwn_.valid())
        (void)poller_.remove(statusOwn_.nativeHandle());
    statusOwn_ = {};
    out_ = {};
    own_ = {};
}

// Where Rephrase is on the network: the address it was given, else what NetSetup has for the interface.
void Link::network(double now)
{
    using Phase = LinkState::Phase;
    bool ready = false;
    if (! settings_.address.empty())
    {
        if (! out_.valid() && (triedMs_ < 0 || now - triedMs_ >= kRetryMs))
        {
            triedMs_ = now;
            const auto address = base::os::Ipv4::parse(settings_.address);
            if (! address)
            {
                if (! missing_)
                    APP_LOG_WARN("link", "link_address %s is not an IPv4 address", settings_.address.c_str());
                missing_ = true;
            }
            else
            {
                const auto broadcast = base::os::Ipv4::parse(settings_.broadcast);
                (void)openOn(*address,
                             broadcast             ? *broadcast
                             : address->loopback() ? base::os::Ipv4{{127, 255, 255, 255}}
                                                   : base::os::Ipv4{{255, 255, 255, 255}},
                             {});
            }
        }
        ready = out_.valid();
        if (! ready)
            state_.phase = Phase::NoNetwork;
    }
    else
    {
        if (! setup_)
        {
            const auto s = base::os::interfaceState(settings_.interface);
            if (! s)
            {
                if (! missing_)
                    APP_LOG_WARN("link", "NET no interface %s yet", settings_.interface.c_str());
                missing_ = true;
                state_.phase = Phase::NoNetwork;
                return;
            }
            port_ = std::make_unique<SystemPort>(settings_.interface, settings_.switchPort);
            const bool manage = settings_.setup && settings_.interface != "lo";
            if (! manage)
                APP_LOG_INFO("link", "NET reads %s's address and changes nothing", settings_.interface.c_str());
            setup_.emplace(*port_, s->mac, manage);
        }
        setup_->tick(now, peerMs_, peer_);
        state_.onTrial = setup_->onTrial();
        if (setup_->generation() != generation_)
        {
            generation_ = setup_->generation();
            closeOwn();
            state_.phase = Phase::NoNetwork; // listens afresh on the new address
            const auto address = ipv4(setup_->address());
            if (! address.empty() && ! openOn(address, ipv4(setup_->broadcast()), ipv4(setup_->netmask())))
                triedMs_ = now;
        }
        else if (! out_.valid() && setup_->state() == NetSetup::State::Ready && now - triedMs_ >= kRetryMs)
        {
            triedMs_ = now;
            (void)openOn(ipv4(setup_->address()), ipv4(setup_->broadcast()), ipv4(setup_->netmask()));
        }
        using S = NetSetup::State;
        switch (setup_->state())
        {
        case S::Ready:
            ready = out_.valid();
            break;
        case S::NoCable:
            state_.phase = Phase::NoCable;
            break;
        case S::Addressing:
            state_.phase = Phase::Addressing;
            break;
        case S::NoAddress:
            state_.phase = Phase::NoNetwork;
            break;
        }
        if (setup_->state() == S::Ready && ! ready)
            state_.phase = Phase::NoNetwork;
    }
    if (ready && state_.phase != Phase::Listening && state_.phase != Phase::On && state_.phase != Phase::NoNumber)
    {
        state_.phase = Phase::Listening;
        state_.number = 0;
        resolvedMs_ = now;
        APP_LOG_INFO("link", "LINK on %s, broadcast %s: listening", own_.text().c_str(), broadcast_.text().c_str());
    }
    state_.address = own_.b;
}

void Link::receive(base::os::UdpSocket& socket, std::uint16_t port, double now)
{
    std::array<std::uint8_t, 1500> buffer;
    for (int i = 0; i < 64; ++i)
    {
        base::os::Ipv4 from;
        std::uint16_t fromPort = 0;
        const int n = socket.receive(buffer, from, fromPort);
        if (n < 0)
            return;
        const std::span<const std::uint8_t> p(buffer.data(), static_cast<std::size_t>(n));
        if (from == own_ && ! own_.empty()) // its own packets, come back
            continue;
        if (! own_.empty() && ! netmask_.empty() && sameNetwork(from.b, own_.b, netmask_.b))
        {
            peerMs_ = now;
            peer_ = from.b;
        }
        if (port == kAnnouncePort)
        {
            if (const auto k = parseKeepalive(p))
                players_.keepalive(*k, from.b, now);
        }
        else if (port == kBeatPort)
        {
            if (const auto b = parseBeat(p))
                players_.beat(*b, from.b, now);
        }
        else if (const auto s = parseStatus(p))
            players_.status(*s, from.b, now);
    }
}

void Link::announce(double now)
{
    using Phase = LinkState::Phase;
    const bool choose = (state_.phase == Phase::Listening && now - resolvedMs_ >= kListenMs) ||
                        state_.phase == Phase::NoNumber ||
                        (state_.phase == Phase::On && players_.numberInUse(state_.number, own_.b, now));
    if (choose)
    {
        const int was = state_.number;
        state_.number = 0;
        for (int n = settings_.number; n <= kLastNumber && state_.number == 0; ++n)
            if (! players_.numberInUse(n, own_.b, now))
                state_.number = n;
        const Phase phase = state_.number != 0 ? Phase::On : Phase::NoNumber;
        if (phase == Phase::On && state_.number != was)
            APP_LOG_INFO("link", "LINK announcing itself as %s, number %d", settings_.name.c_str(), state_.number);
        else if (phase == Phase::NoNumber && state_.phase != Phase::NoNumber)
            APP_LOG_WARN("link", "LINK every number from %d to %d is taken: silent", settings_.number, kLastNumber);
        state_.phase = phase;
        lastKeepaliveMs_ = -1;
    }
    if (state_.phase == Phase::On && (lastKeepaliveMs_ < 0 || now - lastKeepaliveMs_ >= kKeepaliveMs))
    {
        const int peers = players_.count() + players_.snapshot().devices + 1;
        const auto packet = makeKeepalive(settings_.name, state_.number, own_.b, mac_, peers);
        if (! out_.send(packet, broadcast_, kAnnouncePort))
            APP_LOG_DEBUG("link", "keep-alive not sent");
        lastKeepaliveMs_ = now;
    }
}

void Link::run()
{
    (void)poller_.add(stop_.nativeHandle(), base::os::kReadable, kStop);
    if (announceIn_.valid())
        (void)poller_.add(announceIn_.nativeHandle(), base::os::kReadable, kAnnounce);
    if (beatIn_.valid())
        (void)poller_.add(beatIn_.nativeHandle(), base::os::kReadable, kBeat);
    if (statusIn_.valid())
        (void)poller_.add(statusIn_.nativeHandle(), base::os::kReadable, kStatus);
    state_.phase = LinkState::Phase::NoNetwork;
    std::array<bool, kMaxPlayer + 1> present{};
    struct Play
    {
        int state = 0;
        bool playing = false, looping = false;
        std::uint32_t loopBeats = 0, loopFirst = 0;
        bool operator==(const Play&) const = default;
    };
    std::array<Play, kMaxPlayer + 1> plays{};
    std::array<base::os::PollReady, 8> ready;
    for (;;)
    {
        network(nowMs());
        const int n = poller_.wait(ready, kWaitNs);
        const double now = nowMs();
        for (int i = 0; i < n; ++i)
            switch (ready[static_cast<std::size_t>(i)].tag)
            {
            case kStop:
                return;
            case kAnnounce:
                receive(announceIn_, kAnnouncePort, now);
                break;
            case kBeat:
                receive(beatIn_, kBeatPort, now);
                break;
            case kStatus:
                receive(statusIn_, kStatusPort, now);
                break;
            case kStatusOwn:
                receive(statusOwn_, kStatusPort, now);
                break;
            default:
                break;
            }
        players_.expire(now);
        using Phase = LinkState::Phase;
        if (state_.phase == Phase::Listening || state_.phase == Phase::On || state_.phase == Phase::NoNumber)
            announce(now);

        const auto& snapshot = players_.snapshot();
        for (std::size_t p = 1; p < present.size(); ++p)
            if (snapshot.players[p].present != present[p])
            {
                present[p] = snapshot.players[p].present;
                if (present[p])
                    APP_LOG_INFO("link", "LINK player %d joined (%s)", static_cast<int>(p),
                                 snapshot.players[p].name.data());
                else
                    APP_LOG_INFO("link", "LINK player %d left", static_cast<int>(p));
            }
        for (std::size_t p = 1; p < plays.size(); ++p)
        {
            const auto& d = snapshot.players[p];
            const Play play{d.state, d.playing, d.looping, d.loopBeats, d.loopFirst};
            if (d.present && d.hasStatus && ! (play == plays[p]))
            {
                plays[p] = play;
                APP_LOG_INFO("link", "LINK player %d play state %d, playing %d, looping %d, %u beats from %u",
                             static_cast<int>(p), play.state, play.playing ? 1 : 0, play.looping ? 1 : 0,
                             static_cast<unsigned>(play.loopBeats), static_cast<unsigned>(play.loopFirst));
            }
        }
        auto& out = published_.write();
        out.link = snapshot;
        out.state = state_;
        published_.publish();
    }
}
} // namespace prolink
