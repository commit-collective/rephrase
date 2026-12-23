// A TCP connection to another computer over IPv4, for the stems' service (app/StemSplitter.h). Its socket is
// non-blocking: each call waits as long as it is told to and no longer, so its thread can look up in between. Not for
// the audio thread: every call is a system call. Linux: BSD sockets.
#pragma once

#include "base/Result.h"
#include "base/os/Udp.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace base::os
{
class TcpSocket
{
public:
    enum class Io : std::uint8_t
    {
        Done,
        Waiting, // nothing within the time given
        Closed,  // the other side hung up
        Failed,
    };
    struct Moved
    {
        Io io = Io::Failed;
        std::size_t bytes = 0; // with Done
    };

    TcpSocket() noexcept = default;
    ~TcpSocket();
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;
    TcpSocket(TcpSocket&& o) noexcept;
    TcpSocket& operator=(TcpSocket&& o) noexcept;

    // Starts to connect. connected() says when it is.
    static Result<TcpSocket> open(Ipv4 address, std::uint16_t port);
    Io connected(int timeoutMs) noexcept;
    // As many bytes as go at once, once some can
    Moved send(std::span<const std::byte> data, int timeoutMs) noexcept;
    Moved receive(std::span<std::byte> buffer, int timeoutMs) noexcept;

    bool valid() const noexcept { return handle_ >= 0; }

private:
    int handle_ = -1;
};
} // namespace base::os
