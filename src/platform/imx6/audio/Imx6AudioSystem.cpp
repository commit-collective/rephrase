// The unit's audio device (see Imx6AudioSystem.h).
#include "platform/imx6/audio/Imx6AudioSystem.h"

#include "base/Log.h"
#include "platform/imx6/Settings.h"
#include "platform/imx6/io/CodecMap.h"

#include <algorithm>
#include <cstdlib>

namespace platform::imx6
{
namespace
{

std::string pcmSetting(const hal::PlatformSettings& s, const char* key, const char* fallback)
{
    auto v = setting(s, key, fallback);
    return v == "none" || v == "0" ? std::string() : v;
}

float gainSetting(const hal::PlatformSettings& s, const char* key)
{
    const auto v = setting(s, key);
    return v.empty() ? 0.5f : std::clamp(static_cast<float>(std::strtod(v.c_str(), nullptr)), 0.0f, 1.0f);
}
} // namespace

Imx6AudioSystem::Imx6AudioSystem(const base::threads::ThreadMap& map, const hal::PlatformSettings& settings, bool djs,
                                 std::atomic<float>* phonesLevel, std::atomic<bool>* audioLive)
    : map_(map)
{
    codec_.djs = djs;
    codec_.phonesLevel = djs ? phonesLevel : nullptr;
    codec_.audioLive = djs ? audioLive : nullptr;
    codec_.mainPcm = pcmSetting(settings, "main_pcm", djs ? boards::kDjsMainPcm : boards::kMainPcm);
    codec_.phonesPcm = pcmSetting(settings, "phones_pcm", boards::kPhonesPcm);
    codec_.lineInPcm = pcmSetting(settings, "line_in_pcm", boards::kPhonesPcm);
    codec_.loopPcm = djs ? "" : pcmSetting(settings, "filter_loop", boards::kLoopPcm);
    codec_.mainGain = gainSetting(settings, "main_gain");
    codec_.phonesGain = gainSetting(settings, "phones_gain");
    if (const auto m = setting(settings, "audio_map"); ! djs && ! m.empty())
        mapNote_ = io::parseTdmMap(m, codec_.map) ? "audio_map " + m : "audio_map " + m + " IGNORED (bad syntax)";
    if (djs)
    {
        auto output2 = setting(settings, "output2", "master");
        if (output2 != "master" && output2 != "thru" && output2 != "keep")
        {
            APP_LOG_WARN("audio", "output2=%s is not master, thru or keep: takes master", output2.c_str());
            output2 = "master";
        }
        // Logged when audio starts (DjsOutput2::apply), once the log file is open.
        output2_ = std::make_unique<DjsOutput2>(output2 == "keep"   ? DjsOutput2::Mode::Keep
                                                : output2 == "thru" ? DjsOutput2::Mode::Thru
                                                                    : DjsOutput2::Mode::Master);
        codec_.output2 = output2_.get();
    }
    if (! djs && settingBool(settings, "filter_board", true))
    {
        loop_ = std::make_unique<Imx6AnalogLoop>();
        codec_.loop = loop_.get();
    }
}

hal::AudioDeviceInfo Imx6AudioSystem::internal() const
{
    hal::AudioDeviceInfo i;
    i.id = "default";
    i.name = codec_.djs ? "Internal (MAIN, PHONES, LINE IN)" : "Internal (MAIN, OUT 3-8, PHONES, LINE IN, FILTER LOOP)";
    const bool phones = ! codec_.phonesPcm.empty(), lineIn = ! codec_.lineInPcm.empty(),
               loop = ! codec_.loopPcm.empty();
    i.layouts = {{44100.0,
                  lineIn ? (loop ? 4 : 2) : 0,
                  codec_.phonesFirst() + (phones ? (loop ? 4 : 2) : 0),
                  {hal::SampleFormat::S16, hal::SampleFormat::S24}}};
    if (codec_.djs)
        i.layouts.front().formats = {hal::SampleFormat::S24};
    return i;
}

std::vector<hal::AudioDeviceInfo> Imx6AudioSystem::list()
{
    return {internal()};
}

base::Result<std::unique_ptr<hal::AudioDevice>> Imx6AudioSystem::open(const hal::AudioRequest& request)
{
    using R = base::Result<std::unique_ptr<hal::AudioDevice>>;
    if (request.id != "default" && request.id != "int")
        return R::failure("Audio device not found (the template drives the internal codecs: default)", request.id);
    auto d = CodecGroup::open(internal(), request, codec_, map_);
    if (! d)
        return d.error();
    return std::unique_ptr<hal::AudioDevice>(std::move(d.value()));
}

std::string Imx6AudioSystem::describe() const
{
    return "audio " + codec_.mainPcm + (codec_.phonesPcm.empty() ? "" : " + " + codec_.phonesPcm) +
           (mapNote_.empty() ? "" : " (" + mapNote_ + ")") + (loop_ ? ", filter board on" : ", filter board off");
}
} // namespace platform::imx6
