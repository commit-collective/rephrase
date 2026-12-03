#include "link/Link.h"

#include "base/Log.h"
#include "base/os/Poller.h"
#include "base/os/Time.h"
#include "base/threads/Spawn.h"

#include <array>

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

double nowMs() noexcept { return static_cast<double>(base::os::monotonicNs()) / 1e6; }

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
} // namespace

Link::Link(LinkSettings settings) : settings_(std::move(settings)) {}

Link::~Link() { stop(); }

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
    return {};
}

void Link::stop() noexcept
{
    if (! thread_.joinable())
        return;
    stop_.signal();
    thread_.join();
}

bool Link::resolve(double now)
{
    triedMs_ = now;
    base::os::Interface info;
    if (! settings_.address.empty())
    {
        const auto address = base::os::Ipv4::parse(settings_.address);
        if (! address)
        {
            APP_LOG_WARN("link", "link_address %s is not an IPv4 address", settings_.address.c_str());
            return false;
        }
        info.address = *address;
        const auto broadcast = base::os::Ipv4::parse(settings_.broadcast);
        info.broadcast = broadcast ? *broadcast
                       : info.address.loopback() ? base::os::Ipv4 {{127, 255, 255, 255}}
                                                 : base::os::Ipv4 {{255, 255, 255, 255}};
    }
    else if (auto found = base::os::interfaceInfo(settings_.interface))
        info = *found;
    else
        return false;
    if (info.broadcast.empty())
        info.broadcast = {{255, 255, 255, 255}};

    auto out = base::os::UdpSocket::open(info.address, 0, false, true);
    if (! out)
    {
        APP_LOG_WARN("link", "%s (%s)", out.error().message.c_str(), out.error().detail.c_str());
        return false;
    }
    out_ = std::move(out.value());
    // A player sends its status to the address of a device that announces itself. A socket of its own there gets it
    // even when other programs listen on the port too.
    statusOwn_ = listen(info.address, kStatusPort);
    own_ = info.address;
    broadcast_ = info.broadcast;
    mac_ = info.mac;
    state_.address = own_.b;
    state_.phase = LinkState::Phase::Listening;
    resolvedMs_ = now;
    APP_LOG_INFO("link", "LINK on %s, broadcast %s: listening", own_.text().c_str(), broadcast_.text().c_str());
    return true;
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
        if (port == kAnnouncePort)
        {
            if (from == own_ && ! own_.empty()) // its own keep-alive, come back
                continue;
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
    base::os::Poller poller;
    (void) poller.add(stop_.nativeHandle(), base::os::kReadable, kStop);
    if (announceIn_.valid())
        (void) poller.add(announceIn_.nativeHandle(), base::os::kReadable, kAnnounce);
    if (beatIn_.valid())
        (void) poller.add(beatIn_.nativeHandle(), base::os::kReadable, kBeat);
    if (statusIn_.valid())
        (void) poller.add(statusIn_.nativeHandle(), base::os::kReadable, kStatus);
    state_.phase = LinkState::Phase::NoNetwork;
    std::array<bool, kMaxPlayer + 1> present {};
    std::array<base::os::PollReady, 8> ready;
    for (;;)
    {
        double now = nowMs();
        if (state_.phase == LinkState::Phase::NoNetwork && (triedMs_ < 0 || now - triedMs_ >= kRetryMs) &&
            resolve(now) && statusOwn_.valid())
            (void) poller.add(statusOwn_.nativeHandle(), base::os::kReadable, kStatusOwn);
        const int n = poller.wait(ready, kWaitNs);
        now = nowMs();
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
        if (state_.phase != LinkState::Phase::NoNetwork)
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
        auto& out = published_.write();
        out.link = snapshot;
        out.state = state_;
        published_.publish();
    }
}
} // namespace prolink
