#include "base/os/Udp.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef SO_REUSEPORT
#define SO_REUSEPORT 15 // the unit's glibc 2.13 headers predate it. Its kernel may refuse it, which is fine
#endif

namespace base::os
{
namespace
{
sockaddr_in socketAddress(Ipv4 address, std::uint16_t port) noexcept
{
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    std::memcpy(&sa.sin_addr, address.b.data(), 4);
    return sa;
}

bool interfaceRequest(int fd, unsigned long request, const std::string& name, ifreq& r) noexcept
{
    std::memset(&r, 0, sizeof r);
    std::strncpy(r.ifr_name, name.c_str(), IFNAMSIZ - 1);
    return ::ioctl(fd, request, &r) == 0;
}

Ipv4 addressOf(const sockaddr& sa) noexcept
{
    Ipv4 a;
    std::memcpy(a.b.data(), sa.sa_data + 2, 4); // sockaddr_in: the port, then the address
    return a;
}
} // namespace

std::string Ipv4::text() const
{
    char s[16];
    std::snprintf(s, sizeof s, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return s;
}

std::optional<Ipv4> Ipv4::parse(std::string_view text) noexcept
{
    Ipv4 a;
    std::size_t part = 0;
    unsigned value = 0;
    bool digit = false;
    for (const char c : text)
    {
        if (c >= '0' && c <= '9')
        {
            value = value * 10 + static_cast<unsigned>(c - '0');
            if (value > 255)
                return std::nullopt;
            digit = true;
        }
        else if (c == '.' && digit && part < 3)
        {
            a.b[part++] = static_cast<std::uint8_t>(value);
            value = 0;
            digit = false;
        }
        else
            return std::nullopt;
    }
    if (part != 3 || ! digit)
        return std::nullopt;
    a.b[3] = static_cast<std::uint8_t>(value);
    return a;
}

std::optional<Interface> interfaceInfo(const std::string& name) noexcept
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return std::nullopt;
    Interface info;
    ifreq r;
    bool ok = interfaceRequest(fd, SIOCGIFADDR, name, r);
    if (ok)
        info.address = addressOf(r.ifr_addr);
    if (ok && interfaceRequest(fd, SIOCGIFBRDADDR, name, r))
        info.broadcast = addressOf(r.ifr_broadaddr);
    if (ok && interfaceRequest(fd, SIOCGIFHWADDR, name, r))
        std::memcpy(info.mac.data(), r.ifr_hwaddr.sa_data, 6);
    ::close(fd);
    if (! ok || info.address.empty())
        return std::nullopt;
    return info;
}

UdpSocket::~UdpSocket()
{
    if (handle_ >= 0)
        ::close(handle_);
}

UdpSocket::UdpSocket(UdpSocket&& o) noexcept : handle_(o.handle_)
{
    o.handle_ = -1;
}

UdpSocket& UdpSocket::operator=(UdpSocket&& o) noexcept
{
    if (this != &o)
    {
        if (handle_ >= 0)
            ::close(handle_);
        handle_ = o.handle_;
        o.handle_ = -1;
    }
    return *this;
}

Result<UdpSocket> UdpSocket::open(Ipv4 address, std::uint16_t port, bool shared, bool broadcast)
{
    UdpSocket s;
    s.handle_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s.handle_ < 0)
        return Result<UdpSocket>::failure("No network socket", std::strerror(errno));
    const int one = 1;
    if (shared)
    {
        (void)::setsockopt(s.handle_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        (void)::setsockopt(s.handle_, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
    }
    if (broadcast)
        (void)::setsockopt(s.handle_, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    const auto sa = socketAddress(address, port);
    if (::bind(s.handle_, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) != 0)
        return Result<UdpSocket>::failure("Cannot listen on the network",
                                          address.text() + ":" + std::to_string(port) + ": " + std::strerror(errno));
    return s;
}

bool UdpSocket::waitReadable(int timeoutMs) noexcept
{
    pollfd fd{handle_, POLLIN, 0};
    return ::poll(&fd, 1, timeoutMs) > 0 && (fd.revents & POLLIN) != 0;
}

int UdpSocket::receive(std::span<std::uint8_t> buffer, Ipv4& from, std::uint16_t& fromPort) noexcept
{
    sockaddr_in sa{};
    socklen_t length = sizeof sa;
    const auto n = ::recvfrom(handle_, buffer.data(), buffer.size(), 0, reinterpret_cast<sockaddr*>(&sa), &length);
    if (n < 0)
        return -1;
    std::memcpy(from.b.data(), &sa.sin_addr, 4);
    fromPort = ntohs(sa.sin_port);
    return static_cast<int>(n);
}

bool UdpSocket::send(std::span<const std::uint8_t> data, Ipv4 to, std::uint16_t port) noexcept
{
    const auto sa = socketAddress(to, port);
    return ::sendto(handle_, data.data(), data.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(&sa),
                    sizeof sa) == static_cast<ssize_t>(data.size());
}

bool UdpSocket::bindToDevice(const std::string& name) noexcept
{
    return ::setsockopt(handle_, SOL_SOCKET, SO_BINDTODEVICE, name.c_str(), static_cast<socklen_t>(name.size() + 1)) ==
           0;
}
} // namespace base::os
