#include "base/os/Net.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef ETH_P_ARP
#define ETH_P_ARP 0x0806
#endif

namespace base::os
{
namespace
{
constexpr unsigned long kSwitchLink = 0x89f0 + 14; // SIOCDEVPRIVATE + 14 on the DJS-1000's kernel

class Control
{
public:
    Control() noexcept : fd_(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)) {}
    ~Control()
    {
        if (fd_ >= 0)
            ::close(fd_);
    }
    Control(const Control&) = delete;
    Control& operator= (const Control&) = delete;

    bool valid() const noexcept { return fd_ >= 0; }
    bool request(unsigned long request, ifreq& r) const noexcept { return ::ioctl(fd_, request, &r) == 0; }

private:
    int fd_;
};

ifreq named(const std::string& name) noexcept
{
    ifreq r;
    std::memset(&r, 0, sizeof r);
    std::strncpy(r.ifr_name, name.c_str(), IFNAMSIZ - 1);
    return r;
}

Ipv4 addressOf(const sockaddr& sa) noexcept
{
    Ipv4 a;
    std::memcpy(a.b.data(), sa.sa_data + 2, 4); // sockaddr_in: the port, then the address
    return a;
}

void setAddressOf(sockaddr& sa, Ipv4 a) noexcept
{
    sockaddr_in in {};
    in.sin_family = AF_INET;
    std::memcpy(&in.sin_addr, a.b.data(), 4);
    std::memcpy(&sa, &in, sizeof in);
}

Result<void> failed(const char* what, const std::string& name)
{
    return Result<void>::failure(what, name + ": " + std::strerror(errno));
}

Result<void> setOne(const Control& c, const std::string& name, unsigned long request, Ipv4 a, const char* what)
{
    auto r = named(name);
    setAddressOf(r.ifr_addr, a);
    if (! c.request(request, r))
        return failed(what, name);
    return {};
}
} // namespace

std::optional<InterfaceState> interfaceState(const std::string& name) noexcept
{
    Control c;
    if (! c.valid())
        return std::nullopt;
    InterfaceState s;
    auto r = named(name);
    if (! c.request(SIOCGIFFLAGS, r))
        return std::nullopt;
    s.up = (r.ifr_flags & IFF_UP) != 0;
    r = named(name);
    if (c.request(SIOCGIFHWADDR, r))
        std::memcpy(s.mac.data(), r.ifr_hwaddr.sa_data, 6);
    r = named(name);
    if (! c.request(SIOCGIFADDR, r))
        return s; // no address
    s.address = addressOf(r.ifr_addr);
    r = named(name);
    if (c.request(SIOCGIFNETMASK, r))
        s.netmask = addressOf(r.ifr_netmask);
    r = named(name);
    if (c.request(SIOCGIFBRDADDR, r))
        s.broadcast = addressOf(r.ifr_broadaddr);
    return s;
}

int switchLink(const std::string& name, int& error) noexcept
{
    Control c;
    if (! c.valid())
    {
        error = errno;
        return -1;
    }
    int link = 0;
    auto r = named(name);
    r.ifr_data = reinterpret_cast<char*>(&link);
    if (! c.request(kSwitchLink, r))
    {
        error = errno;
        return -1;
    }
    error = 0;
    return link != 0 ? 1 : 0;
}

int carrier(const std::string& name) noexcept
{
    const std::string path = "/sys/class/net/" + name + "/carrier";
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    char c = 0;
    const auto n = ::read(fd, &c, 1); // refused (EINVAL) while the interface is down
    ::close(fd);
    return n == 1 && (c == '0' || c == '1') ? c - '0' : -1;
}

Result<void> mayConfigure(const std::string& name)
{
    Control c;
    auto r = named(name);
    if (! c.valid() || ! c.request(SIOCGIFFLAGS, r) || ! c.request(SIOCSIFFLAGS, r))
        return failed("Cannot change the interface", name);
    return {};
}

Result<void> bringUp(const std::string& name)
{
    Control c;
    auto r = named(name);
    if (! c.valid() || ! c.request(SIOCGIFFLAGS, r))
        return failed("Cannot read the interface", name);
    r.ifr_flags = static_cast<short>(r.ifr_flags | IFF_UP);
    if (! c.request(SIOCSIFFLAGS, r))
        return failed("Cannot bring the interface up", name);
    return {};
}

Result<void> setAddress(const std::string& name, Ipv4 address, Ipv4 netmask, Ipv4 broadcast)
{
    Control c;
    if (! c.valid())
        return failed("No socket", name);
    if (auto r = setOne(c, name, SIOCSIFADDR, address, "Cannot set the address"); ! r)
        return r;
    if (auto r = setOne(c, name, SIOCSIFNETMASK, netmask, "Cannot set the netmask"); ! r)
        return r;
    return setOne(c, name, SIOCSIFBRDADDR, broadcast, "Cannot set the broadcast address");
}

Result<void> clearAddress(const std::string& name)
{
    Control c;
    if (! c.valid())
        return failed("No socket", name);
    return setOne(c, name, SIOCSIFADDR, Ipv4 {}, "Cannot clear the address"); // 0.0.0.0 removes it
}

ArpSocket::~ArpSocket()
{
    if (handle_ >= 0)
        ::close(handle_);
}

ArpSocket::ArpSocket(ArpSocket&& o) noexcept : handle_(o.handle_), index_(o.index_) { o.handle_ = -1; }

ArpSocket& ArpSocket::operator= (ArpSocket&& o) noexcept
{
    if (this != &o)
    {
        if (handle_ >= 0)
            ::close(handle_);
        handle_ = o.handle_;
        index_ = o.index_;
        o.handle_ = -1;
    }
    return *this;
}

Result<ArpSocket> ArpSocket::open(const std::string& name)
{
    ArpSocket s;
    s.index_ = static_cast<int>(::if_nametoindex(name.c_str()));
    if (s.index_ == 0)
        return Result<ArpSocket>::failure("No such interface", name);
    s.handle_ = ::socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, htons(ETH_P_ARP));
    if (s.handle_ < 0)
        return Result<ArpSocket>::failure("No ARP socket", std::strerror(errno));
    sockaddr_ll sa {};
    sa.sll_family = AF_PACKET;
    sa.sll_protocol = htons(ETH_P_ARP);
    sa.sll_ifindex = s.index_;
    if (::bind(s.handle_, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) != 0)
        return Result<ArpSocket>::failure("Cannot bind the ARP socket", name + ": " + std::strerror(errno));
    return s;
}

bool ArpSocket::send(std::span<const std::uint8_t> packet) noexcept
{
    sockaddr_ll sa {};
    sa.sll_family = AF_PACKET;
    sa.sll_protocol = htons(ETH_P_ARP);
    sa.sll_ifindex = index_;
    sa.sll_halen = 6;
    std::memset(sa.sll_addr, 0xff, 6);
    return ::sendto(handle_, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) ==
           static_cast<ssize_t>(packet.size());
}

int ArpSocket::receive(std::span<std::uint8_t> buffer) noexcept
{
    const auto n = ::recv(handle_, buffer.data(), buffer.size(), 0);
    return n < 0 ? -1 : static_cast<int>(n);
}
} // namespace base::os
