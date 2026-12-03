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

// The registers behind the two lines, from the i.MX6 reference manual and the GPL board file: the GPIO bank's
// DR (level written) at 0, GDIR (1 = output) at 4 and PSR (the pad's level) at 8, and the IOMUXC's mux control
// (mode 5 = GPIO, bit 4 = input path forced on) and pad control of the pad that carries the line. Neither pad
// has an input select in GPIO mode.
constexpr long kIomuxc = 0x020E0000;

struct LineRegs
{
    int line;
    const char* pad;
    long bank;
    int bit;
    long muxOffset, padOffset;
};

constexpr LineRegs kLines[] = {
    {DjsOutput2::kMuteLine, "DISP0_DAT10", 0x020A8000, 31, 0x0198, 0x04AC},
    {DjsOutput2::kSelectLine, "DISP0_DAT11", 0x020AC000, 5, 0x019C, 0x04B0},
};

const volatile std::uint32_t* mapPage(int fd, long base) noexcept
{
    void* m = ::mmap(nullptr, 4096, PROT_READ, MAP_SHARED, fd, base);
    return m == MAP_FAILED ? nullptr : static_cast<const volatile std::uint32_t*>(m);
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
    const auto* iomuxc = mapPage(fd, kIomuxc);
    for (const auto& l : kLines)
    {
        const auto* gpio = mapPage(fd, l.bank);
        if (gpio == nullptr || iomuxc == nullptr)
            APP_LOG_WARN("audio", "OUTPUT2 %s: cannot map the registers of line %d: %s", when, l.line,
                         std::strerror(errno));
        else
            APP_LOG_INFO("audio", "OUTPUT2 %s: line %d (%s) gdir=%u dr=%u pad=%u mux=0x%02x pad_ctl=0x%05x", when,
                         l.line, l.pad, (gpio[1] >> l.bit) & 1u, (gpio[0] >> l.bit) & 1u, (gpio[2] >> l.bit) & 1u,
                         iomuxc[l.muxOffset / 4], iomuxc[l.padOffset / 4]);
        if (gpio != nullptr)
            ::munmap(const_cast<std::uint32_t*>(gpio), 4096);
    }
    if (iomuxc != nullptr)
        ::munmap(const_cast<std::uint32_t*>(iomuxc), 4096);
    ::close(fd);
}

bool DjsOutput2::write(int fd, int line, unsigned char level, const char* what) noexcept
{
    ssize_t n = -1;
    if (::lseek(fd, line, SEEK_SET) == line)
        do
            n = ::write(fd, &level, 1);
        while (n < 0 && errno == EINTR);
    if (n != 1)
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
    static constexpr const char* kNames[] = {"master", "thru", "keep"};
    APP_LOG_INFO("audio", "OUTPUT2 mode %s", kNames[static_cast<int>(mode_)]);
    logLevels("as found");
    if (mode_ == Mode::Keep)
        return;
    const bool master = mode_ == Mode::Master;
    const int fd = ::open(gpioPath_.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0)
    {
        APP_LOG_WARN("audio", "OUTPUT2 cannot open %s: %s", gpioPath_.c_str(), std::strerror(errno));
        return;
    }
    if (write(fd, kMuteLine, 1, "mute"))
    {
        sleepMs(50);
        (void) write(fd, kSelectLine, master ? 1 : 0, master ? "select MASTER" : "select INPUT THRU");
        sleepMs(500);
        (void) write(fd, kMuteLine, 0, "unmute"); // even if the select failed, so OUTPUT 2 is never left muted
    }
    ::close(fd);
    logLevels("after");
}
} // namespace platform::imx6
