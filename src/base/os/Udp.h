// UDP datagrams over IPv4 and the addresses of a network interface, for Pro DJ Link (link/Link.h). Non-blocking
// sockets that a Poller waits on. Not for the audio thread: every call is a system call. Linux: BSD sockets.
#pragma once

#include "base/Result.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace base::os
{
struct Ipv4
{
    std::array<std::uint8_t, 4> b{};

    bool empty() const noexcept { return b[0] == 0 && b[1] == 0 && b[2] == 0 && b[3] == 0; }
    bool loopback() const noexcept { return b[0] == 127; }
    bool operator==(const Ipv4&) const = default;
    std::string text() const;
    static std::optional<Ipv4> parse(std::string_view text) noexcept;
};

struct Interface
{
    Ipv4 address, broadcast;
    std::array<std::uint8_t, 6> mac{};
};

// The address, broadcast address and MAC of a network interface ("eth0"), or nothing while it has no address.
std::optional<Interface> interfaceInfo(const std::string& name) noexcept;

class UdpSocket
{
public:
    UdpSocket() noexcept = default;
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&& o) noexcept;
    UdpSocket& operator=(UdpSocket&& o) noexcept;

    // A socket bound to `address` (empty: every address) and `port` (0: any). `shared` lets other programs bind the
    // same port (SO_REUSEADDR, and SO_REUSEPORT where the kernel has it), as every Pro DJ Link program must.
    // `broadcast` allows sending to a broadcast address.
    static Result<UdpSocket> open(Ipv4 address, std::uint16_t port, bool shared, bool broadcast);

    // One datagram into `buffer`: its size, or -1 when none is waiting.
    int receive(std::span<std::uint8_t> buffer, Ipv4& from, std::uint16_t& fromPort) noexcept;
    bool send(std::span<const std::uint8_t> data, Ipv4 to, std::uint16_t port) noexcept;
    // Waits up to `timeoutMs` for a datagram. True when one is waiting.
    bool waitReadable(int timeoutMs) noexcept;
    // Sends and receives only through the interface `name` (SO_BINDTODEVICE, needs root), as a DHCP client must
    // before it has an address.
    bool bindToDevice(const std::string& name) noexcept;

    bool valid() const noexcept { return handle_ >= 0; }
    int nativeHandle() const noexcept { return handle_; }

private:
    int handle_ = -1;
};
} // namespace base::os
