// The lamps (surface/LampRules.h): how bright dim and the brightness setting light them, and what the panel is sent.
#include "hal/Input.h"
#include "platform/imx6/io/PanelCodec.h"
#include "surface/LampRules.h"

#include <cstdio>

namespace
{
using surface::LampBrightness;
using surface::LampMode;
namespace lc = surface::lampcolour;

int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

struct Panel final : hal::Panel
{
    hal::PanelCaps caps() const noexcept override { return {}; }
    base::Result<void> start(hal::TriggerSink*) override { return {}; }
    void stop() override {}
    bool pop(hal::ControlEvent&) noexcept override { return false; }
    void setLamp(hal::Control c, hal::Rgb, std::uint8_t level) noexcept override
    {
        levels[static_cast<std::size_t>(c)] = level;
    }
    void setBrightness(std::uint8_t s) noexcept override { step = s; }
    std::uint8_t of(hal::Control c) const noexcept { return levels[static_cast<std::size_t>(c)]; }
    std::array<std::uint8_t, hal::kControlCount> levels{};
    int step = 0;
};

void dim()
{
    CHECK(surface::resolve({LampMode::Dim, lc::white}, 0).level == surface::kDimWhiteLevel);
    CHECK(surface::resolve({LampMode::Dim, lc::red}, 0).level == surface::kDimLevel);
    surface::LampState blink{LampMode::BlinkSlow, lc::green}; // its dark half, 300 ms in
    blink.offRgb = lc::white;
    const auto dark = surface::resolve(blink, 300);
    CHECK(dark.rgb == lc::white && dark.level == surface::kDimWhiteLevel);
    for (const auto mode : {LampMode::Dim, LampMode::Faint}) // the darkest setting still shows them
        CHECK(surface::resolve({mode, lc::white}, 0, LampBrightness::Dimmed3).level > 0);
}

void brightness()
{
    hal::Control mono = hal::Control::Count, colour = hal::Control::Count;
    for (std::size_t i = 0; i < hal::kControlCount; ++i)
    {
        const auto c = static_cast<hal::Control>(i);
        if (hal::info(c).lamp == hal::LampKind::Mono)
            mono = c;
        else if (hal::info(c).lamp == hal::LampKind::Rgb)
            colour = c;
    }
    surface::LampFrame frame;
    frame[mono].mode = frame[colour].mode = LampMode::On;
    Panel p;
    surface::apply(frame, 0, LampBrightness::Normal, p);
    CHECK(p.of(colour) == 255 && p.of(mono) == 255 && p.step == 4);
    surface::apply(frame, 0, LampBrightness::Dimmed1, p);
    CHECK(p.of(colour) == 128 && p.of(mono) == 255 && p.step == 3); // a lit button stays lit, the panel dims it
    surface::apply(frame, 0, LampBrightness::Dimmed3, p);
    CHECK(p.of(colour) == 64 && p.step == 1);
}

void sent()
{
    namespace io = platform::imx6::io;
    for (const bool djs : {false, true})
    {
        const auto at = static_cast<std::size_t>(djs ? io::djs1000::kTxBrightnessOffset : io::kTxBrightnessOffset);
        io::TxFrame f(djs);
        f.finish();
        CHECK(f.bytes()[at] == 4);
        f.setBrightness(2);
        f.finish();
        CHECK(f.bytes()[at] == 2);
        const auto before = f.bytes();
        CHECK(f.setLamp(hal::Control::UsbConnect, {255, 255, 255}, 255)); // the USB light, alone
        int changed = 0;
        for (std::size_t i = 0; i < before.size(); ++i)
            changed += before[i] != f.bytes()[i];
        CHECK(changed == 1 && (! djs || (f.bytes()[0x69] & 3) == 1));
    }
}
} // namespace

int main()
{
    dim();
    brightness();
    sent();
    std::printf("lamp rules: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures == 0 ? 0 : 1;
}
