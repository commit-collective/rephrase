// The unit's audio device (freesp16 v2 platform/imx6/audio): "default" (= "int"), the internal CodecGroup — MAIN,
// OUT 3-4, 5-6, 7-8 on the AK4458, PHONES and LINE IN on the AK4452, the analog filter's send and return.
//
// Settings: main_pcm / phones_pcm / line_in_pcm / filter_loop (the send/return PCM, none = off),
// audio_map=<port>:<L>/<R>,…, main_gain, phones_gain, filter_board=0 (no GPIO / DAC writes), output2=master|thru|keep
// (the DJS-1000's OUTPUT 2, Output2.h).
#pragma once

#include "hal/Platform.h"
#include "platform/imx6/audio/AnalogLoop.h"
#include "platform/imx6/audio/CodecGroup.h"
#include "platform/imx6/audio/Output2.h"

#include <memory>

namespace platform::imx6
{
class Imx6AudioSystem final : public hal::AudioSystem
{
public:
    Imx6AudioSystem(const base::threads::ThreadMap& map, const hal::PlatformSettings& settings, bool djs = false,
                    std::atomic<float>* phonesLevel = nullptr, std::atomic<bool>* audioLive = nullptr);
    std::vector<hal::AudioDeviceInfo> list() override;
    base::Result<std::unique_ptr<hal::AudioDevice>> open(const hal::AudioRequest& request) override;
    std::string describe() const;

private:
    hal::AudioDeviceInfo internal() const;

    const base::threads::ThreadMap& map_;
    CodecOptions codec_;
    std::unique_ptr<Imx6AnalogLoop> loop_;
    std::unique_ptr<DjsOutput2> output2_;
    std::string mapNote_;
};
} // namespace platform::imx6
