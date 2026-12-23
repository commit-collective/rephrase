#include "base/os/Tcp.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace base::os
{
namespace
{
// Whether `events` came within the time. An error or a hang-up counts: the call after it says which.
bool ready(int fd, short events, int timeoutMs) noexcept
{
    pollfd p{fd, events, 0};
    return ::poll(&p, 1, timeoutMs) > 0;
}

TcpSocket::Io failed() noexcept
{
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
        return TcpSocket::Io::Waiting;
    return errno == EPIPE || errno == ECONNRESET ? TcpSocket::Io::Closed : TcpSocket::Io::Failed;
}
} // namespace

TcpSocket::~TcpSocket()
{
    if (handle_ >= 0)
        ::close(handle_);
}

TcpSocket::TcpSocket(TcpSocket&& o) noexcept : handle_(o.handle_)
{
    o.handle_ = -1;
}

TcpSocket& TcpSocket::operator=(TcpSocket&& o) noexcept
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

Result<TcpSocket> TcpSocket::open(Ipv4 address, std::uint16_t port)
{
    TcpSocket s;
    s.handle_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s.handle_ < 0)
        return Result<TcpSocket>::failure("No network socket", std::strerror(errno));
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    std::memcpy(&sa.sin_addr, address.b.data(), 4);
    if (::connect(s.handle_, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) != 0 && errno != EINPROGRESS)
        return Result<TcpSocket>::failure("Cannot connect",
                                          address.text() + ":" + std::to_string(port) + ": " + std::strerror(errno));
    return s;
}

TcpSocket::Io TcpSocket::connected(int timeoutMs) noexcept
{
    if (! ready(handle_, POLLOUT, timeoutMs))
        return Io::Waiting;
    int error = 0;
    socklen_t length = sizeof error;
    return ::getsockopt(handle_, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0 ? Io::Done : Io::Failed;
}

TcpSocket::Moved TcpSocket::send(std::span<const std::byte> data, int timeoutMs) noexcept
{
    if (! ready(handle_, POLLOUT, timeoutMs))
        return {Io::Waiting};
    const auto n = ::send(handle_, data.data(), data.size(), MSG_NOSIGNAL);
    return n >= 0 ? Moved{Io::Done, static_cast<std::size_t>(n)} : Moved{failed()};
}

TcpSocket::Moved TcpSocket::receive(std::span<std::byte> buffer, int timeoutMs) noexcept
{
    if (! ready(handle_, POLLIN, timeoutMs))
        return {Io::Waiting};
    const auto n = ::recv(handle_, buffer.data(), buffer.size(), 0);
    if (n > 0)
        return {Io::Done, static_cast<std::size_t>(n)};
    return {n == 0 ? Io::Closed : failed()};
}
} // namespace base::os
