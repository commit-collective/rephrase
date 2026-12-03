// The DJS-1000's OUTPUT 2 (see Output2.h).
#include "platform/imx6/audio/Output2.h"

#include "base/Log.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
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
// The i.MX6's GPIO banks 4 and 5, from the SoC's reference manual: DR (the level written) at 0, PSR (the pad) at 8.
constexpr long kGpio4 = 0x020A8000, kGpio5 = 0x020AC000;

bool readBank(int fd, long base, int bit, unsigned& dr, unsigned& psr) noexcept
{
    void* m = ::mmap(nullptr, 4096, PROT_READ, MAP_SHARED, fd, base);
    if (m == MAP_FAILED)
        return false;
    const volatile std::uint32_t* r = static_cast<const volatile std::uint32_t*>(m);
    dr = (r[0] >> bit) & 1u;
    psr = (r[2] >> bit) & 1u;
    ::munmap(m, 4096);
    return true;
}
} // namespace

void DjsOutput2::logLevels(const char* when) noexcept
{
    const int fd = ::open("/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC);
    if (fd < 0)
    {
        APP_LOG_WARN("audio", "OUTPUT2 %s: cannot read the lines, /dev/mem: %s", when, std::strerror(errno));
        return;
    }
    unsigned muteDr = 0, mutePsr = 0, selectDr = 0, selectPsr = 0;
    if (readBank(fd, kGpio4, 31, muteDr, mutePsr) && readBank(fd, kGpio5, 5, selectDr, selectPsr))
        APP_LOG_INFO("audio", "OUTPUT2 %s: line 127 dr=%u pad=%u, line 133 dr=%u pad=%u", when, muteDr, mutePsr,
                     selectDr, selectPsr);
    else
        APP_LOG_WARN("audio", "OUTPUT2 %s: cannot map the GPIO registers: %s", when, std::strerror(errno));
    ::close(fd);
}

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
    logLevels("as found");
    const int fd = ::open(gpioPath_.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0)
    {
        APP_LOG_WARN("audio", "OUTPUT2 cannot open %s: %s", gpioPath_.c_str(), std::strerror(errno));
        return;
    }
    if (write(fd, kMuteLine, 0, "mute"))
    {
        sleepMs(50);
        const bool selected = write(fd, kSelectLine, master_ ? 1 : 0, master_ ? "select MASTER" : "select INPUT THRU");
        sleepMs(500);
        if (selected)
            (void) write(fd, kMuteLine, 1, "unmute");
    }
    ::close(fd);
    logLevels("after");
}
} // namespace platform::imx6
