// The DJS-1000's OUTPUT 2 (the 1/4" jacks). One AK4452 DAC feeds both master outputs. OUTPUT 1 (RCA) takes it
// directly, OUTPUT 2 through an analog switch that picks the master or LINE IN passed through. Two GPIOs drive it,
// written through /dev/gpiodrv (seek to the line, write one byte, never read(): a read turns the line into an input):
//
//   SIGNAL_SEL  GPIO5_IO05, line 133: 1 = MASTER, 0 = INPUT THRU
//   L2MUTE      GPIO4_IO31, line 127: 1 = OUTPUT 2 muted, 0 = OUTPUT 2 plays
//
// The kernel sets neither. The unit's own app mutes, selects 50 ms later and unmutes 500 ms after that, and so does
// apply(). In keep mode it writes nothing. It logs the mode and both lines' registers before and after, read
// through /dev/mem (read only, never written). DJS-1000 only: on the SP-16 line 133 is the analog filter's select
// (AnalogLoop.h).
#pragma once

#include <string>

namespace platform::imx6
{
class DjsOutput2
{
public:
    static constexpr int kSelectLine = 4 * 32 + 5;
    static constexpr int kMuteLine = 3 * 32 + 31;

    enum class Mode
    {
        Master,
        Thru,
        Keep, // write neither line
    };

    explicit DjsOutput2(Mode mode, std::string gpio = "/dev/gpiodrv") : mode_(mode), gpioPath_(std::move(gpio)) {}

    // Once the PCMs run, on the thread that started them (never the audio thread): it sleeps 550 ms.
    void apply() noexcept;
    // Logs lines 127 and 133 as the registers show them, read only.
    static void logLevels(const char* when) noexcept;

private:
    bool write(int fd, int line, unsigned char level, const char* what) noexcept;

    Mode mode_;
    std::string gpioPath_;
};
} // namespace platform::imx6
