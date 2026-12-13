// The unit's internal audio device (see CodecGroup.h).
#include "platform/imx6/audio/CodecGroup.h"

#include "base/os/Time.h"
#include "base/rt/RealtimeContract.h"
#include "base/threads/Spawn.h"
#include "platform/imx6/audio/AnalogLoop.h"
#include "platform/imx6/audio/Output2.h"
#include "platform/imx6/io/CodecMap.h"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace platform::imx6
{
struct CodecGroup::Pcm
{
    snd_pcm_t* pcm = nullptr;
    snd_pcm_uframes_t period = 0, buffer = 0; // what the driver granted
    ~Pcm()
    {
        if (pcm != nullptr)
        {
            snd_pcm_drop(pcm);
            snd_pcm_close(pcm);
        }
    }
};

namespace
{
std::string alsaError(const std::string& pcm, const char* what, int err)
{
    return pcm + ": " + what + ": " + snd_strerror(err);
}

// One stream at 44.1 kHz, `channels` × `format`, the request's period; non-blocking unless `blocking`.
base::Result<std::unique_ptr<CodecGroup::Pcm>> openPcm(const std::string& name, snd_pcm_stream_t stream,
                                                       snd_pcm_format_t format, unsigned channels, unsigned rate,
                                                       snd_pcm_uframes_t period, unsigned periods, bool blocking)
{
    using R = base::Result<std::unique_ptr<CodecGroup::Pcm>>;
    auto p = std::make_unique<CodecGroup::Pcm>();
    if (int e = snd_pcm_open(&p->pcm, name.c_str(), stream, blocking ? 0 : SND_PCM_NONBLOCK); e < 0)
    {
        p->pcm = nullptr;
        return R::failure("The internal audio device is not available", alsaError(name, "open", e));
    }
    snd_pcm_hw_params_t* hw = nullptr;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_uframes_t buffer = period * periods;
    int e = snd_pcm_hw_params_any(p->pcm, hw);
    if (e >= 0)
        e = snd_pcm_hw_params_set_access(p->pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED);
    if (e >= 0)
        e = snd_pcm_hw_params_set_format(p->pcm, hw, format);
    if (e >= 0)
        e = snd_pcm_hw_params_set_channels(p->pcm, hw, channels);
    if (e >= 0)
        e = snd_pcm_hw_params_set_rate(p->pcm, hw, rate, 0);
    if (e >= 0)
        e = snd_pcm_hw_params_set_period_size(p->pcm, hw, period, 0);
    if (e >= 0)
        e = snd_pcm_hw_params_set_buffer_size_near(p->pcm, hw, &buffer);
    if (e >= 0)
        e = snd_pcm_hw_params(p->pcm, hw);
    if (e < 0)
        return R::failure("The internal audio device refuses the format", alsaError(name, "hw_params", e));
    snd_pcm_hw_params_get_period_size(hw, &p->period, nullptr);
    snd_pcm_hw_params_get_buffer_size(hw, &p->buffer);
    snd_pcm_sw_params_t* sw = nullptr;
    snd_pcm_sw_params_alloca(&sw);
    snd_pcm_sw_params_current(p->pcm, sw);
    snd_pcm_sw_params_set_start_threshold(p->pcm, sw, stream == SND_PCM_STREAM_PLAYBACK ? period : 1);
    snd_pcm_sw_params_set_avail_min(p->pcm, sw, period);
    if (int s = snd_pcm_sw_params(p->pcm, sw); s < 0)
        return R::failure("The internal audio device refuses the start settings", alsaError(name, "sw_params", s));
    return p;
}

// The DJS-1000's software parameters, the unit's own app's and the diagnostic's: a stream never starts on its own
// (all start together, CodecGroup::start), never stops on an underrun, and a playback plays silence where data is
// missing.
void setStartTogether(snd_pcm_t* pcm, bool playback) noexcept
{
    snd_pcm_sw_params_t* sw = nullptr;
    snd_pcm_sw_params_alloca(&sw);
    snd_pcm_sw_params_current(pcm, sw);
    snd_pcm_uframes_t boundary = 0;
    snd_pcm_sw_params_get_boundary(sw, &boundary);
    snd_pcm_sw_params_set_start_threshold(pcm, sw, boundary);
    snd_pcm_sw_params_set_stop_threshold(pcm, sw, boundary);
    if (playback)
    {
        snd_pcm_sw_params_set_silence_threshold(pcm, sw, 0);
        snd_pcm_sw_params_set_silence_size(pcm, sw, boundary);
    }
    snd_pcm_sw_params(pcm, sw);
}

const char* stateName(snd_pcm_state_t s) noexcept
{
    switch (s)
    {
    case SND_PCM_STATE_OPEN:
        return "OPEN";
    case SND_PCM_STATE_SETUP:
        return "SETUP";
    case SND_PCM_STATE_PREPARED:
        return "PREPARED";
    case SND_PCM_STATE_RUNNING:
        return "RUNNING";
    case SND_PCM_STATE_XRUN:
        return "XRUN";
    case SND_PCM_STATE_DRAINING:
        return "DRAINING";
    case SND_PCM_STATE_PAUSED:
        return "PAUSED";
    case SND_PCM_STATE_SUSPENDED:
        return "SUSPENDED";
    case SND_PCM_STATE_DISCONNECTED:
        return "DISCONNECTED";
    default:
        return "?";
    }
}

float peakOf(const float* a, const float* b, int frames, float gain) noexcept
{
    float p = 0;
    for (const float* x : {a, b})
        if (x != nullptr)
            for (int i = 0; i < frames; ++i)
                p = std::max(p, std::fabs(x[i]));
    return std::min(1.0f, p * gain);
}

void raisePeak(std::atomic<float>& peak, float p) noexcept
{
    if (p > peak.load(std::memory_order_relaxed))
        peak.store(p, std::memory_order_relaxed);
}

const char* const kOutputNames[] = {"MAIN L", "MAIN R", "OUT 3",    "OUT 4",    "OUT 5",         "OUT 6",
                                    "OUT 7",  "OUT 8",  "PHONES L", "PHONES R", "FILTER SEND L", "FILTER SEND R"};
const char* const kInputNames[] = {"LINE IN L", "LINE IN R", "FILTER RETURN L", "FILTER RETURN R"};

// Whether a request for `asked` channels (−1 = all) reaches past the first `upTo`.
bool wants(int asked, int upTo) noexcept
{
    return asked < 0 || asked > upTo;
}
} // namespace

CodecGroup::CodecGroup(hal::AudioDeviceInfo info, const CodecOptions& options, const base::threads::ThreadMap& map)
    : info_(std::move(info)), options_(options), map_(map)
{
}

CodecGroup::~CodecGroup()
{
    stop();
}

base::Result<std::unique_ptr<CodecGroup>> CodecGroup::open(hal::AudioDeviceInfo info, const hal::AudioRequest& request,
                                                           const CodecOptions& options,
                                                           const base::threads::ThreadMap& map)
{
    using R = base::Result<std::unique_ptr<CodecGroup>>;
    if (std::abs(request.rate - 44100.0) > 0.5)
        return R::failure("The internal audio device runs at 44.1 kHz only", std::to_string(request.rate));
    std::unique_ptr<CodecGroup> d(new CodecGroup(std::move(info), options, map));
    const auto period =
        static_cast<snd_pcm_uframes_t>(std::clamp(request.periodFrames, hal::kMinPeriodFrames, hal::kMaxPeriodFrames));
    const auto periods = static_cast<unsigned>(std::clamp(request.periods, hal::kMinPeriods, hal::kMaxPeriods));
    const auto mainFormat = options.djs ? SND_PCM_FORMAT_S24_LE : SND_PCM_FORMAT_S16_LE;
    const int mainChannels = options.djs ? 2 : boards::kMainPcmChannels;
    auto main =
        openPcm(options.mainPcm, SND_PCM_STREAM_PLAYBACK, mainFormat, mainChannels, 44100, period, periods, true);
    if (! main)
        return main.error();
    d->main_ = std::move(main.value());
    if (options.djs)
        setStartTogether(d->main_->pcm, true);
    // The periods the driver granted (the buffer may come out another size than asked).
    const auto granted = d->main_->period > 0 ? d->main_->buffer / d->main_->period : periods;
    d->format_ = {44100.0, static_cast<int>(period), static_cast<int>(granted),
                  0,       options.phonesFirst(),    options.djs ? hal::SampleFormat::S24 : hal::SampleFormat::S16};
    d->note_ += "MAIN buffer " + std::to_string(d->main_->buffer) + " frames; ";
    if (! options.phonesPcm.empty() && wants(request.outputChannels, options.phonesFirst()))
    {
        if (auto p = openPcm(options.phonesPcm, SND_PCM_STREAM_PLAYBACK, SND_PCM_FORMAT_S24_LE, 2, 44100, period,
                             periods, false))
        {
            d->phones_ = std::move(p.value());
            if (options.djs)
                setStartTogether(d->phones_->pcm, true);
            d->linked_ = snd_pcm_link(d->main_->pcm, d->phones_->pcm) == 0; // one start for both, best effort
            d->note_ += "PHONES buffer " + std::to_string(d->phones_->buffer) + " frames" +
                        (d->linked_ ? " (linked); " : " (not linked); ");
            d->format_.outputChannels += 2;
        }
        else
            d->note_ += "PHONES unavailable (" + p.error().detail + "); ";
    }
    if (! options.lineInPcm.empty() && wants(request.inputChannels, 0))
    {
        if (auto c = openPcm(options.lineInPcm, SND_PCM_STREAM_CAPTURE, SND_PCM_FORMAT_S24_LE, 2, 44100, period,
                             periods, false))
        {
            d->lineIn_ = std::move(c.value());
            d->format_.inputChannels = 2;
            if (options.djs) // on the DJS-1000 it starts with the others and never stops on an overrun
            {
                setStartTogether(d->lineIn_->pcm, false);
                d->lineLinked_ = snd_pcm_link(d->main_->pcm, d->lineIn_->pcm) == 0;
                d->note_ += d->lineLinked_ ? "LINE IN linked; " : "LINE IN not linked; ";
            }
        }
        else
            d->note_ += "LINE IN unavailable (" + c.error().detail + "); ";
    }
    // The filter loop follows PHONES and LINE IN (its channels come after theirs).
    if (! options.loopPcm.empty() && d->phones_ && wants(request.outputChannels, io::kSendFirst))
    {
        if (auto p = openPcm(options.loopPcm, SND_PCM_STREAM_PLAYBACK, SND_PCM_FORMAT_S24_LE, 2, 44100, period, periods,
                             false))
        {
            d->send_ = std::move(p.value());
            d->format_.outputChannels += 2;
        }
        else
            d->note_ += "FILTER SEND unavailable (" + p.error().detail + "); ";
    }
    if (! options.loopPcm.empty() && d->lineIn_ && wants(request.inputChannels, 2))
    {
        if (auto c = openPcm(options.loopPcm, SND_PCM_STREAM_CAPTURE, SND_PCM_FORMAT_S24_LE, 2, 44100, period, periods,
                             false))
        {
            d->return_ = std::move(c.value());
            d->format_.inputChannels += 2;
        }
        else
            d->note_ += "FILTER RETURN unavailable (" + c.error().detail + "); ";
    }
    for (int c = 0; c < d->format_.outputChannels; ++c)
        d->outputNames_.push_back({kOutputNames[options.djs && c >= 2 ? io::kPhonesFirst + c - 2 : c]});
    for (int c = 0; c < d->format_.inputChannels; ++c)
        d->inputNames_.push_back({kInputNames[c]});
    if (options.djs)
        d->mainBytes_.assign(period * 2, 0);
    else
        d->tdm_.assign(period * boards::kMainPcmChannels, 0);
    d->phonesBytes_.assign(period * 2, 0);
    d->lineBytes_.assign(period * 2, 0);
    d->sendBytes_.assign(period * 2, 0);
    d->returnBytes_.assign(period * 2, 0);
    d->buffers_.allocate(d->format_.inputChannels, d->format_.outputChannels, static_cast<int>(period));
    return d;
}

hal::AnalogLoop* CodecGroup::analogLoop() noexcept
{
    return options_.loop;
}

std::string CodecGroup::describe() const
{
    const std::string layout = options_.djs ? " stereo S24 (MAIN)"
                                            : " TDM16 S16 (MAIN " + std::to_string(options_.map[0].left) + "/" +
                                                  std::to_string(options_.map[0].right) + ")";
    return options_.mainPcm + layout + (phones_ ? ", PHONES " + options_.phonesPcm : "") +
           (linked_ ? " (linked)" : "") + (lineIn_ ? ", LINE IN " + options_.lineInPcm : "") +
           (send_ ? ", FILTER SEND" : "") + (return_ ? ", FILTER RETURN " + options_.loopPcm : "") +
           (note_.empty() ? "" : "; " + note_);
}

base::Result<void> CodecGroup::start(hal::AudioCallback& callback)
{
    if (thread_.joinable())
        return {};
    callback_ = &callback;
    callback.prepare(format_);
    quit_.store(false, std::memory_order_release);
    lost_.store(false, std::memory_order_release);
    snd_pcm_prepare(main_->pcm);
    if (phones_ && ! linked_)
        snd_pcm_prepare(phones_->pcm);
    if (send_)
        snd_pcm_prepare(send_->pcm);
    if (options_.djs && lineIn_ && ! lineLinked_)
        snd_pcm_prepare(lineIn_->pcm);
    if (const int r = prefill(); r < 0)
        return base::Result<void>::failure("MAIN cannot start", snd_strerror(r));
    for (auto* c : {options_.djs ? nullptr : lineIn_.get(), return_.get()}) // the DJS's LINE IN started above
        if (c != nullptr)
        {
            snd_pcm_prepare(c->pcm);
            snd_pcm_start(c->pcm);
        }
    auto t = base::threads::spawn(map_, base::threads::Role::Audio, [this] { run(); }, "audio");
    if (! t)
        return base::Result<void>::failure("The audio thread cannot start", t.error().detail);
    thread_ = std::move(t.value());
    if (options_.output2 != nullptr)
        options_.output2->apply(); // on this thread, with the streams running
    return {};
}

void CodecGroup::stop()
{
    if (options_.audioLive)
        options_.audioLive->store(false, std::memory_order_release);
    quit_.store(true, std::memory_order_release);
    if (thread_.joinable())
        thread_.join();
    if (options_.audioLive)
        options_.audioLive->store(false, std::memory_order_release);
    for (auto* p : {main_.get(), phones_.get(), lineIn_.get(), send_.get(), return_.get()})
        if (p != nullptr)
            snd_pcm_drop(p->pcm);
}

int CodecGroup::prefill() noexcept
{
    // One period of silence ahead of the first computed one (the write below then blocks one period at most).
    std::fill(mainBytes_.begin(), mainBytes_.end(), 0);
    std::fill(tdm_.begin(), tdm_.end(), std::int16_t{0});
    std::fill(phonesBytes_.begin(), phonesBytes_.end(), 0);
    std::fill(sendBytes_.begin(), sendBytes_.end(), 0);
    const auto period = static_cast<snd_pcm_uframes_t>(format_.periodFrames);
    if (options_.djs)
    {
        // The DJS-1000 starts as its own app does: both playback buffers full of silence, then one start for the
        // streams linked to MAIN, and the others just after.
        // MAIN must take its whole buffer and start, or its blocking write would wait for ever. PHONES and LINE IN
        // are best effort, their failures counted.
        for (snd_pcm_uframes_t done = 0; done + period <= main_->buffer; done += period)
            if (const auto n = snd_pcm_writei(main_->pcm, mainBytes_.data(), period);
                n != static_cast<snd_pcm_sframes_t>(period))
                return n < 0 ? static_cast<int>(n) : -EIO;
        if (phones_)
            fillSilence(*phones_);
        if (const int r = snd_pcm_start(main_->pcm); r < 0)
            return r;
        if (phones_ && ! linked_ && snd_pcm_start(phones_->pcm) < 0)
            errors_.fetch_add(1, std::memory_order_relaxed);
        if (lineIn_ && ! lineLinked_ && snd_pcm_state(lineIn_->pcm) != SND_PCM_STATE_RUNNING &&
            snd_pcm_start(lineIn_->pcm) < 0)
            errors_.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    (void)snd_pcm_writei(
        main_->pcm, options_.djs ? static_cast<void*>(mainBytes_.data()) : static_cast<void*>(tdm_.data()), period);
    if (phones_)
        (void)snd_pcm_writei(phones_->pcm, phonesBytes_.data(), period);
    if (send_)
        (void)snd_pcm_writei(send_->pcm, sendBytes_.data(), period);
    return 0;
}

void CodecGroup::fillSilence(Pcm& p) noexcept
{
    const auto period = static_cast<snd_pcm_uframes_t>(format_.periodFrames);
    std::fill(phonesBytes_.begin(), phonesBytes_.end(), 0);
    for (snd_pcm_uframes_t done = 0; done + period <= p.buffer; done += period)
        if (snd_pcm_writei(p.pcm, phonesBytes_.data(), period) != static_cast<snd_pcm_sframes_t>(period))
            return;
}

bool CodecGroup::writeMain() noexcept
{
    const auto period = static_cast<snd_pcm_uframes_t>(format_.periodFrames);
    snd_pcm_uframes_t done = 0;
    while (done < period)
    {
        const void* next = options_.djs ? static_cast<void*>(mainBytes_.data() + done * 2)
                                        : static_cast<void*>(tdm_.data() + done * boards::kMainPcmChannels);
        const auto n = snd_pcm_writei(main_->pcm, next, period - done);
        if (n >= 0)
        {
            done += static_cast<snd_pcm_uframes_t>(n);
            continue;
        }
        if (n == -EINTR || n == -EAGAIN)
            continue;
        lastError_.store(static_cast<int>(n), std::memory_order_relaxed);
        if (n == -EPIPE || n == -ESTRPIPE)
            xruns_.fetch_add(1, std::memory_order_relaxed);
        else
            errors_.fetch_add(1, std::memory_order_relaxed);
        if (! restartMain(static_cast<int>(n)))
            return false;
    }
    return true;
}

bool CodecGroup::restartMain(int error) noexcept
{
    // An xrun is recovered (prepare); any other error (a DMA timeout, -EIO; a stream left in a bad state) gets the
    // stream stopped and prepared again, a few times, before the device counts as lost. The streams then restart on
    // the prefilled period.
    for (int attempt = 0; attempt < 50 && ! quit_.load(std::memory_order_acquire); ++attempt)
    {
        int r = snd_pcm_recover(main_->pcm, error, 1);
        if (r < 0)
        {
            snd_pcm_drop(main_->pcm);
            r = snd_pcm_prepare(main_->pcm);
        }
        if (r == 0)
        {
            if (phones_ && ! linked_)
                snd_pcm_prepare(phones_->pcm);
            if (send_)
                snd_pcm_prepare(send_->pcm);
            r = prefill();
            if (r == 0)
                return true;
        }
        error = r;
        lastError_.store(r, std::memory_order_relaxed);
        errors_.fetch_add(1, std::memory_order_relaxed);
        base::os::sleepForNs(20'000'000);
    }
    return false;
}

void CodecGroup::writeAux(Pcm& p, const std::int32_t* bytes) noexcept
{
    const auto period = static_cast<snd_pcm_uframes_t>(format_.periodFrames);
    const auto n = snd_pcm_writei(p.pcm, bytes, period);
    if (n == static_cast<snd_pcm_sframes_t>(period))
        return;
    auxDrops_.fetch_add(1, std::memory_order_relaxed); // full, short or an xrun: never wait for it
    if (n != -EPIPE)
        return;
    if (! options_.djs)
    {
        snd_pcm_prepare(p.pcm); // restarts at its threshold
        return;
    }
    // On the DJS-1000 a stream never starts on its own. PHONES leaves MAIN's group (preparing a linked stream would
    // prepare MAIN too), then restarts alone on a buffer of silence.
    if (&p == phones_.get() && linked_)
    {
        snd_pcm_unlink(p.pcm);
        linked_ = false;
    }
    if (snd_pcm_prepare(p.pcm) == 0)
    {
        fillSilence(p);
        if (snd_pcm_start(p.pcm) < 0)
            errors_.fetch_add(1, std::memory_order_relaxed);
    }
}

void CodecGroup::readCapture(Pcm& p, std::int32_t* bytes, int firstInput) noexcept
{
    const auto period = static_cast<snd_pcm_sframes_t>(format_.periodFrames);
    snd_pcm_t* pcm = p.pcm;
    auto avail = snd_pcm_avail_update(pcm);
    if (avail < 0) // an overrun (or the device is gone): restart the capture
    {
        captureGaps_.fetch_add(1, std::memory_order_relaxed);
        if (&p == lineIn_.get() && lineLinked_) // alone, or MAIN would be prepared with it
        {
            snd_pcm_unlink(pcm);
            lineLinked_ = false;
        }
        snd_pcm_prepare(pcm);
        snd_pcm_start(pcm);
        avail = 0;
    }
    if (avail > 2 * period) // one period behind, never more than two
        snd_pcm_forward(pcm, static_cast<snd_pcm_uframes_t>(avail - 2 * period));
    float* l = buffers_.input(firstInput);
    float* r = buffers_.input(firstInput + 1);
    if (avail >= period && snd_pcm_readi(pcm, bytes, static_cast<snd_pcm_uframes_t>(period)) == period)
    {
        io::unpackS24(bytes, static_cast<int>(period), l, r);
        return;
    }
    captureGaps_.fetch_add(1, std::memory_order_relaxed);
    std::fill(l, l + period, 0.0f);
    std::fill(r, r + period, 0.0f);
}

void CodecGroup::run() noexcept
{
    const int frames = format_.periodFrames;
    std::array<const float*, 2 * io::kTdmPairs> logical{};
    std::uint64_t index = 0;
    // The panel releases its mute once audio runs: on the DJS-1000 about a second later, as its own app does.
    const std::uint64_t liveAt = options_.djs ? static_cast<std::uint64_t>(44100 / frames) : 0;
    std::int64_t wake = base::os::monotonicNs();
    const std::int64_t periodNs = static_cast<std::int64_t>(frames) * 1'000'000'000 / 44100;
    while (! quit_.load(std::memory_order_acquire))
    {
        const std::int64_t workFrom = base::os::monotonicNs();
        if (lineIn_)
            readCapture(*lineIn_, lineBytes_.data(), 0);
        if (return_)
            readCapture(*return_, returnBytes_.data(), 2);
        for (int c = 0; c < format_.outputChannels; ++c)
        {
            float* out = const_cast<float*>(buffers_.output(c));
            std::fill(out, out + frames, 0.0f);
        }
        const std::int64_t begin = base::os::monotonicNs();
        {
            const base::rt::ScopedRealtimeThread realtime; // the debug builds' allocation checks
            callback_->process(buffers_.io(index, wake));
        }
        const std::int64_t spent = base::os::monotonicNs() - begin;
        raisePeak(mainPeak_, peakOf(buffers_.output(0), buffers_.output(1), frames, options_.mainGain));
        if (options_.djs)
            io::packS24(buffers_.output(0), buffers_.output(1), frames, options_.mainGain, mainBytes_.data());
        else
        {
            for (int c = 0; c < 2 * io::kTdmPairs; ++c)
                logical[static_cast<std::size_t>(c)] = buffers_.output(c);
            io::packTdm(logical, frames, options_.map, options_.mainGain, tdm_.data());
        }
        if (phones_)
        {
            const float level = options_.phonesLevel ? options_.phonesLevel->load(std::memory_order_relaxed) : 1.0f;
            raisePeak(phonesPeak_,
                      peakOf(buffers_.output(options_.phonesFirst()), buffers_.output(options_.phonesFirst() + 1),
                             frames, options_.phonesGain * level));
            io::packS24(buffers_.output(options_.phonesFirst()), buffers_.output(options_.phonesFirst() + 1), frames,
                        options_.phonesGain * level, phonesBytes_.data());
            writeAux(*phones_, phonesBytes_.data());
        }
        if (send_)
        {
            io::packS24(buffers_.output(io::kSendFirst), buffers_.output(io::kSendFirst + 1), frames, 1.0f,
                        sendBytes_.data());
            writeAux(*send_, sendBytes_.data());
        }
        // The work up to MAIN's write, which waits for room on the device and so is not work.
        periodSpread_.add(static_cast<float>(base::os::monotonicNs() - workFrom) / static_cast<float>(periodNs));
        if (! writeMain())
        {
            if (options_.audioLive)
                options_.audioLive->store(false, std::memory_order_release);
            lost_.store(true, std::memory_order_release);
            callback_->stopped();
            return;
        }
        if (options_.audioLive && index == liveAt && ! quit_.load(std::memory_order_acquire))
            options_.audioLive->store(true, std::memory_order_release);
        const std::int64_t now = base::os::monotonicNs();
        loadPermille_.store(static_cast<std::uint32_t>(std::clamp<std::int64_t>(spent * 1000 / periodNs, 0, 10000)),
                            std::memory_order_relaxed);
        wake = now;
        ++index;
        periods_.fetch_add(1, std::memory_order_relaxed);
    }
}

std::string CodecGroup::watch() noexcept
{
    // The peaks are reset here. The state and delay come from the driver (hw devices answer from any thread).
    auto stream = [](const char* name, Pcm* p, std::atomic<float>* peak)
    {
        std::string s = name;
        if (peak != nullptr)
        {
            const float v = peak->exchange(0.0f, std::memory_order_relaxed);
            char db[32];
            if (v > 0)
                std::snprintf(db, sizeof db, " peak=%.1f dB", 20.0 * std::log10(static_cast<double>(v)));
            else
                std::snprintf(db, sizeof db, " peak=silent");
            s += db;
        }
        if (p == nullptr)
            return s + " closed";
        snd_pcm_sframes_t delay = 0;
        const int r = snd_pcm_delay(p->pcm, &delay);
        s += std::string(" ") + stateName(snd_pcm_state(p->pcm));
        s += r == 0 ? " delay=" + std::to_string(delay) : " delay=error " + std::to_string(r);
        return s;
    };
    return stream("MAIN", main_.get(), &mainPeak_) + ", " + stream("PHONES", phones_.get(), &phonesPeak_) + ", " +
           stream("LINE IN", lineIn_.get(), nullptr);
}

hal::AudioStats CodecGroup::stats() const noexcept
{
    hal::AudioStats s;
    s.periods = periods_.load(std::memory_order_relaxed);
    s.xruns = xruns_.load(std::memory_order_relaxed);
    s.auxDrops = auxDrops_.load(std::memory_order_relaxed);
    s.captureGaps = captureGaps_.load(std::memory_order_relaxed);
    s.errors = errors_.load(std::memory_order_relaxed);
    s.lastError = lastError_.load(std::memory_order_relaxed);
    s.outputLatencyFrames = static_cast<std::int64_t>(format_.periodFrames) * format_.periods;
    s.inputLatencyFrames = lineIn_ ? format_.periodFrames : 0;
    s.load = static_cast<float>(loadPermille_.load(std::memory_order_relaxed)) / 1000.0f;
    return s;
}
} // namespace platform::imx6
