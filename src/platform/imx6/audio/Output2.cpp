// The DJS-1000's OUTPUT 2 (see Output2.h).
#include "platform/imx6/audio/Output2.h"

#include "base/Log.h"

#include <fcntl.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace platform::imx6
{
namespace
{
void sleepMs(long ms) noexcept
{
    timespec t {ms / 1000, (ms % 1000) * 1'000'000};
    while (::nanosleep(&t, &t) != 0 && errno == EINTR)
    {
    }
}
} // namespace

bool DjsOutput2::write(int fd, int line, unsigned char level, const char* what) noexcept
{
    if (::lseek(fd, line, SEEK_SET) != line || ::write(fd, &level, 1) != 1)
    {
        APP_LOG_WARN("audio", "OUTPUT2 %s: write to %s line %d failed: %s", what, gpioPath_.c_str(), line,
                     std::strerror(errno));
        return false;
    }
    APP_LOG_INFO("audio", "OUTPUT2 %s: line %d = %u", what, line, level);
    return true;
}

void DjsOutput2::apply() noexcept
{
    const int fd = ::open(gpioPath_.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0)
    {
        APP_LOG_WARN("audio", "OUTPUT2 cannot open %s: %s", gpioPath_.c_str(), std::strerror(errno));
        return;
    }
    if (write(fd, kMuteLine, 1, "mute"))
    {
        sleepMs(50);
        const bool selected = write(fd, kSelectLine, master_ ? 1 : 0, master_ ? "select MASTER" : "select INPUT THRU");
        sleepMs(500);
        if (selected)
            (void) write(fd, kMuteLine, 0, "unmute");
    }
    ::close(fd);
}
} // namespace platform::imx6
