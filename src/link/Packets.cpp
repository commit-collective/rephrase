#include "link/Packets.h"

#include <algorithm>
#include <cstring>

namespace prolink
{
namespace
{
constexpr std::uint8_t kMagic[] = {0x51, 0x73, 0x70, 0x74, 0x31, 0x57, 0x6D, 0x4A, 0x4F, 0x4C}; // "Qspt1WmJOL"

bool hasMagic(std::span<const std::uint8_t> p, std::uint8_t type) noexcept
{
    return p.size() > 0x0a && std::equal(std::begin(kMagic), std::end(kMagic), p.begin()) && p[0x0a] == type;
}

std::uint32_t u32(std::span<const std::uint8_t> p, std::size_t at) noexcept
{
    return static_cast<std::uint32_t>(p[at]) << 24 | static_cast<std::uint32_t>(p[at + 1]) << 16 |
           static_cast<std::uint32_t>(p[at + 2]) << 8 | p[at + 3];
}

int u16(std::span<const std::uint8_t> p, std::size_t at) noexcept
{
    return p[at] << 8 | p[at + 1];
}

Name name(std::span<const std::uint8_t> p, std::size_t at) noexcept
{
    Name n{};
    for (std::size_t i = 0; i < n.size() - 1 && at + i < p.size(); ++i)
    {
        const auto c = p[at + i];
        if (c < 32 || c > 126)
            break;
        n[i] = static_cast<char>(c);
    }
    return n;
}

int bpm(int field) noexcept
{
    return field == 0xffff ? -1 : field;
}
} // namespace

double Status::tempo() const noexcept
{
    return bpm100 <= 0 ? 0.0 : bpm100 / 100.0 * pitch / kPitchNormal;
}

double pitchPercent(std::uint32_t pitch) noexcept
{
    return (static_cast<double>(pitch) / kPitchNormal - 1.0) * 100.0;
}

std::optional<Keepalive> parseKeepalive(std::span<const std::uint8_t> p) noexcept
{
    if (! hasMagic(p, 0x06) || p.size() < 0x30)
        return std::nullopt;
    Keepalive k;
    k.number = p[0x24];
    k.name = name(p, 0x0c);
    std::copy_n(p.begin() + 0x26, 6, k.mac.begin());
    std::copy_n(p.begin() + 0x2c, 4, k.address.begin());
    k.mixer = p.size() >= 0x36 && p[0x25] == 2 && p[0x34] == 3;
    return k;
}

std::optional<Status> parseStatus(std::span<const std::uint8_t> p) noexcept
{
    if (! hasMagic(p, 0x0a) || p.size() < 0xa8)
        return std::nullopt;
    Status s;
    s.number = p[0x21];
    s.name = name(p, 0x0b);
    s.source = p[0x28];
    s.slot = p[0x29];
    s.trackId = u32(p, 0x2c);
    s.usb = p[0x6f] == 0; // 4 for none, others while it comes or goes
    s.sd = p[0x73] == 0;
    s.state = p[0x7b];
    s.flags = p[0x89];
    s.pitch = u32(p, 0x8c);
    s.bpm100 = bpm(u16(p, 0x92)); // a sampler gives its tempo without a track
    const auto beat = u32(p, 0xa0);
    s.beat = beat == 0xffffffffu ? 0 : beat;
    s.barBeat = p[0xa6] >= 1 && p[0xa6] <= 4 ? p[0xa6] : 0;
    if (p.size() >= 0x1ca)
    {
        const auto start = u32(p, 0x1b6), end = u32(p, 0x1be);
        if (start != 0 || end != 0)
        {
            s.loop = true;
            s.loopStartMs = start * 65.536; // counted in 65.536 ms
            s.loopEndMs = end * 65.536;
            s.loopBeats = u16(p, 0x1c8);
        }
    }
    return s;
}

std::optional<Beat> parseBeat(std::span<const std::uint8_t> p) noexcept
{
    if (! hasMagic(p, 0x28) || p.size() < 0x5d || p[0x5c] < 1 || p[0x5c] > 4)
        return std::nullopt;
    Beat b;
    b.number = p[0x21];
    b.pitch = static_cast<std::uint32_t>(p[0x55]) << 16 | static_cast<std::uint32_t>(p[0x56]) << 8 | p[0x57];
    b.bpm100 = bpm(u16(p, 0x5a));
    b.barBeat = p[0x5c];
    return b;
}

std::array<std::uint8_t, 0x36> makeKeepalive(std::string_view name, int number, Address address, Mac mac,
                                             int peers) noexcept
{
    std::array<std::uint8_t, 0x36> p{};
    std::copy(std::begin(kMagic), std::end(kMagic), p.begin());
    p[0x0a] = 0x06;
    std::copy_n(name.begin(), std::min<std::size_t>(name.size(), 20), p.begin() + 0x0c);
    p[0x20] = 0x01; // 01, the subtype 02 and the packet's length
    p[0x21] = 0x02;
    p[0x23] = static_cast<std::uint8_t>(p.size());
    p[0x24] = static_cast<std::uint8_t>(number);
    p[0x25] = 0x01;
    std::copy(mac.begin(), mac.end(), p.begin() + 0x26);
    std::copy(address.begin(), address.end(), p.begin() + 0x2c);
    p[0x30] = static_cast<std::uint8_t>(std::clamp(peers, 1, 255));
    p[0x34] = 0x01; // a player's kind: a mixer says 3
    return p;
}
} // namespace prolink
