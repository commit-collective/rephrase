// A network interface's set-up, for the link thread (link/NetSetup.h): its state, the cable, its address, and an ARP
// socket. Linux: ioctls on a socket, sysfs and a packet socket. Changing anything needs root. Not for the audio
// thread: every call is a system call.
#pragma once

#include "base/Result.h"
#include "base/os/Udp.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace base::os
{
struct InterfaceState
{
    bool up = false;
    Ipv4 address, netmask, broadcast; // empty while it has no address
    std::array<std::uint8_t, 6> mac {};
};

// Nothing when there is no such interface.
std::optional<InterfaceState> interfaceState(const std::string& name) noexcept;

// The DJS-1000's LINK port sits behind an Ethernet switch, and its kernel's Ethernet driver answers the device-private
// request SIOCDEVPRIVATE + 14 (0x89fe) with the switch's link bit for that port: an int, written through the ifreq's
// data pointer, 1 when a cable is in and linked. It reads the port's status register twice. It also points the
// driver's PHY at that port for good, as the unit's own app does once a second, and logs a kernel line each time. It
// writes nothing to the switch. The driver refuses it while the interface is down. Returns 1 or 0, or -1 with `error`
// set (an errno) when the request is refused or unknown.
int switchLink(const std::string& name, int& error) noexcept;

// The kernel's carrier (/sys/class/net/<name>/carrier): 1, 0, or -1 when it cannot be read.
int carrier(const std::string& name) noexcept;

// Whether this process may change the interface: it sets the interface's flags to what they are.
Result<void> mayConfigure(const std::string& name);
Result<void> bringUp(const std::string& name);
Result<void> setAddress(const std::string& name, Ipv4 address, Ipv4 netmask, Ipv4 broadcast);
Result<void> clearAddress(const std::string& name);

// ARP over Ethernet on one interface: requests out to the broadcast MAC, every ARP packet in (its own as well).
class ArpSocket
{
public:
    ArpSocket() noexcept = default;
    ~ArpSocket();
    ArpSocket(const ArpSocket&) = delete;
    ArpSocket& operator= (const ArpSocket&) = delete;
    ArpSocket(ArpSocket&& o) noexcept;
    ArpSocket& operator= (ArpSocket&& o) noexcept;

    static Result<ArpSocket> open(const std::string& name);
    bool send(std::span<const std::uint8_t> packet) noexcept;
    int receive(std::span<std::uint8_t> buffer) noexcept; // its size, -1 when none is waiting

    bool valid() const noexcept { return handle_ >= 0; }

private:
    int handle_ = -1, index_ = 0;
};
} // namespace base::os
