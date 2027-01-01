#include "app/TrackReader.h"

#include "base/Log.h"
#include "base/os/File.h"
#include "base/threads/Spawn.h"
#include "link/Nfs.h"
#include "media/ByteSource.h"
#include "media/Clip.h"
#include "media/TrackFile.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <new>
#include <span>
#include <utility>

namespace app
{
namespace
{
constexpr std::size_t kKnown = 8;
constexpr float kGain = 0.5f; // a mastered track is about 6 dB over what the decks bring on LINE IN
constexpr int kTries = 4;     // of a call to a player, for about 4 s in all
constexpr double kLookSeconds = 10;
constexpr std::size_t kPiece = 1 << 14; // frames read at a time for PHONES: a take waits for no more

using Clock = std::chrono::steady_clock;

std::int64_t frameAt(double ms, double rate)
{
    return std::llround(std::max(ms, 0.0) / 1000 * rate);
}

// The middle of the ten seconds whose waveform moves the most: where the audio is easiest to lay over it
double busiestMs(std::span<const base::WaveColumn> columns, double perSecond)
{
    const auto look = static_cast<std::size_t>(kLookSeconds * perSecond);
    if (look == 0 || columns.size() <= look)
        return 0;
    double sum = 0, most = -1;
    std::size_t at = 0;
    const auto moves = [&](std::size_t i)
    { return std::fabs(static_cast<double>(columns[i + 1].loudness() - columns[i].loudness())); };
    for (std::size_t i = 0; i + 1 < columns.size(); ++i)
    {
        sum += moves(i);
        if (i >= look)
            sum -= moves(i - look);
        if (i + 1 >= look && sum > most)
        {
            most = sum;
            at = i + 1 - look;
        }
    }
    return (static_cast<double>(at) / perSecond + kLookSeconds / 2) * 1000;
}
} // namespace

struct TrackReader::OpenTrack
{
    prolink::TrackKey key;
    std::shared_ptr<const prolink::TrackWave> wave;
    base::os::MappedFile mapped; // on the bench
    std::unique_ptr<prolink::NfsClient> nfs;
    prolink::NfsClient::File remote;
    std::unique_ptr<media::ByteSource> bytes;
    std::unique_ptr<media::TrackFile> file;
    double start = 0; // the frame its beat grid counts from
};

TrackReader::TrackReader(const base::threads::ThreadMap& map)
{
    if (auto t = base::threads::spawn(map, base::threads::Role::Tracks, [this] { run(); }))
        thread_ = std::move(t.value());
    else
        APP_LOG_WARN("direct", "no thread to read tracks: %s", t.error().message.c_str());
}

TrackReader::~TrackReader()
{
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
}

void TrackReader::prepare(std::vector<Track> tracks)
{
    std::erase_if(tracks, [](const auto& t) { return t.wave == nullptr || t.wave->file.empty(); });
    bool more = false;
    {
        const std::lock_guard lock(mutex_);
        wanted_ = std::move(tracks);
        more = unopened() != nullptr;
    }
    if (more)
        wake_.notify_all();
}

const TrackReader::Track* TrackReader::unopened() const
{
    const auto now = Clock::now();
    const auto at = std::find_if(
        wanted_.begin(), wanted_.end(),
        [&](const Track& t)
        {
            return std::none_of(
                known_.begin(), known_.end(), [&](const auto& k)
                { return k.key == t.key && k.wave == t.wave && (k.state == State::Ready || now - k.since < kRetry); });
        });
    return at != wanted_.end() ? &*at : nullptr;
}

TrackReader::State TrackReader::state(const Track& track) const
{
    const std::lock_guard lock(mutex_);
    const auto at = std::find_if(known_.begin(), known_.end(),
                                 [&](const auto& k) { return k.key == track.key && k.wave == track.wave; });
    return at != known_.end() ? at->state : State::Unknown;
}

void TrackReader::note(const Track& track, State state)
{
    const std::lock_guard lock(mutex_);
    std::erase_if(known_, [&](const auto& k) { return k.key == track.key; });
    known_.push_back({track.key, track.wave, state, Clock::now()});
    if (known_.size() > kKnown)
        known_.pop_front();
}

void TrackReader::read(Job job)
{
    {
        const std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
}

void TrackReader::cancel(std::uint32_t ticket)
{
    const std::lock_guard lock(mutex_);
    std::erase_if(jobs_, [&](const auto& j) { return j.ticket == ticket; });
}

void TrackReader::forget(const prolink::TrackKey& key)
{
    const std::lock_guard lock(mutex_);
    std::erase_if(known_, [&](const auto& k) { return k.key == key; });
}

bool TrackReader::popResult(Result& out)
{
    const std::lock_guard lock(mutex_);
    if (results_.empty())
        return false;
    out = std::move(results_.front());
    results_.pop_front();
    return true;
}

void TrackReader::close(const prolink::TrackKey& key)
{
    open_.remove_if([&](const auto& o) { return o->key == key; });
}

TrackReader::OpenTrack* TrackReader::open(const Track& track, std::string& error)
{
    open_.remove_if([&](const auto& o) { return o->key == track.key && o->wave != track.wave; });
    for (auto it = open_.begin(); it != open_.end(); ++it)
        if ((*it)->key == track.key)
        {
            open_.splice(open_.end(), open_, it);
            return open_.back().get();
        }
    while (open_.size() >= kKept) // one that is on no deck first, else the one used the longest ago
    {
        auto out = open_.begin();
        {
            const std::lock_guard lock(mutex_);
            const auto idle = std::find_if(open_.begin(), open_.end(),
                                           [&](const auto& o)
                                           {
                                               return std::none_of(wanted_.begin(), wanted_.end(),
                                                                   [&](const auto& t) { return t.key == o->key; });
                                           });
            if (idle != open_.end())
                out = idle;
        }
        forget((*out)->key);
        open_.erase(out);
    }
    const auto since = Clock::now();
    auto o = std::make_unique<OpenTrack>();
    o->key = track.key;
    o->wave = track.wave;
    if (track.wave->local)
    {
        auto mapped = base::os::MappedFile::open(track.wave->file);
        if (! mapped)
        {
            error = mapped.error().message;
            return nullptr;
        }
        o->mapped = std::move(mapped).value();
        const auto all = o->mapped.bytes();
        o->bytes = std::make_unique<media::ByteSource>(
            all.size(),
            [all](std::uint64_t at, std::size_t count) -> base::Result<std::vector<std::uint8_t>>
            {
                const auto part = all.subspan(static_cast<std::size_t>(at), count);
                const auto* first = reinterpret_cast<const std::uint8_t*>(part.data());
                return std::vector<std::uint8_t>(first, first + part.size());
            });
    }
    else
    {
        o->nfs = std::make_unique<prolink::NfsClient>(track.own, base::os::Ipv4{track.key.player}, track.portmapPort,
                                                      &stop_);
        o->nfs->tries = kTries;
        std::string path = track.wave->file;
        path.erase(0, path.find_first_not_of('/'));
        auto remote = o->nfs->open(track.key.slot, path);
        if (! remote)
        {
            error = remote.error().message;
            return nullptr;
        }
        o->remote = std::move(remote).value();
        o->bytes = std::make_unique<media::ByteSource>(
            o->remote.size, [&from = *o](std::uint64_t at, std::size_t count)
            { return from.nfs->readPart(from.remote, static_cast<std::uint32_t>(at), count); });
    }
    auto file = media::TrackFile::open(*o->bytes);
    if (! file)
    {
        error = file.error().message;
        return nullptr;
    }
    o->file = std::move(file).value();
    const auto& wave = *track.wave;
    if (wave.detailed)
        o->start = media::findStart(*o->file, wave.columns, wave.perSecond, busiestMs(wave.columns, wave.perSecond));
    if (o->start < 0)
    {
        error = o->bytes->error();
        return nullptr;
    }
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count();
    APP_LOG_INFO("direct", "OPEN track %u: %s at %.0f Hz, starts at frame %.0f, %llu KB read in %lld ms",
                 static_cast<unsigned>(track.key.id), media::kindName(o->file->kind()), o->file->rate(), o->start,
                 static_cast<unsigned long long>(o->bytes->fetched() >> 10), static_cast<long long>(took));
    open_.push_back(std::move(o));
    return open_.back().get();
}

TrackReader::Result TrackReader::perform(const Job& job)
{
    Result r;
    r.ticket = job.ticket;
    const auto since = Clock::now();
    const std::size_t parts = job.cut.stretches.size(), seam = 2 * static_cast<std::size_t>(engine::kSeamFrames);
    std::vector<float> tails(parts * seam), part;
    // A drive taken out and put back gives its files new handles: a track already open is opened once more
    for (int attempt = 0; attempt < 2 && ! stop_; ++attempt)
    {
        const bool kept =
            std::any_of(open_.begin(), open_.end(), [&](const auto& o) { return o->key == job.track.key; });
        OpenTrack* o = open(job.track, r.error);
        if (o == nullptr)
            break;
        const auto before = o->bytes->fetched();
        r.audio.assign(2 * static_cast<std::size_t>(job.cut.startOf(parts, job.rate)), 0.0f);
        bool whole = true;
        for (std::size_t i = 0; i < parts && whole; ++i)
        {
            const std::size_t from = 2 * static_cast<std::size_t>(job.cut.startOf(i, job.rate));
            const std::size_t to = 2 * static_cast<std::size_t>(job.cut.startOf(i + 1, job.rate));
            part.assign(to - from + seam, 0.0f);
            whole = media::cut(*o->file, o->start + job.cut.stretches[i].fromMs / 1000 * o->file->rate(), job.rate,
                               kGain, part);
            const auto end = part.begin() + static_cast<std::ptrdiff_t>(to - from);
            std::copy(part.begin(), end, r.audio.begin() + static_cast<std::ptrdiff_t>(from));
            std::copy(end, part.end(), tails.begin() + static_cast<std::ptrdiff_t>(i * seam));
        }
        if (whole)
        {
            joinStretches(job.cut, job.rate, r.audio, tails);
            const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count();
            APP_LOG_INFO("direct", "READ %d beats at %.0f ms of track %u, %llu KB in %lld ms", job.cut.beats,
                         job.cut.stretches.front().fromMs, static_cast<unsigned>(job.track.key.id),
                         static_cast<unsigned long long>((o->bytes->fetched() - before) >> 10),
                         static_cast<long long>(took));
            return r;
        }
        r.error = o->bytes->error();
        close(job.track.key);
        if (! kept)
            break;
    }
    r.audio.clear();
    if (r.error.empty())
        r.error = "The track does not read";
    return r;
}

void TrackReader::feed(Feed f)
{
    const bool more = hungry(f);
    {
        const std::lock_guard lock(mutex_);
        feed_ = std::move(f);
    }
    if (more)
        wake_.notify_all();
}

bool TrackReader::hungry(const Feed& f) noexcept
{
    if (f.to == nullptr)
        return false;
    const auto held = f.to->range();
    const auto from = frameAt(f.fromMs, f.to->rate());
    return held.id != f.id || from < held.from || from > held.to || held.to < frameAt(f.toMs, f.to->rate());
}

std::string TrackReader::fill(const Feed& f)
{
    std::string error;
    OpenTrack* o = open(f.track, error);
    if (o == nullptr)
        return error;
    const double rate = o->file->rate();
    const auto from = frameAt(f.fromMs, rate);
    if (const auto held = f.to->range(); held.id != f.id || from < held.from || from > held.to)
        f.to->restart(f.id, rate, from);
    std::vector<float> piece(2 * kPiece);
    if (o->file->read(f.to->range().to + std::llround(o->start), kPiece, piece.data()))
    {
        f.to->append(piece.data(), kPiece, kGain);
        return {};
    }
    error = o->bytes->error();
    close(f.track.key);
    return error.empty() ? "The track does not read" : error;
}

void TrackReader::run()
{
    std::unique_lock lock(mutex_);
    for (;;)
    {
        wake_.wait(lock, [this] { return stop_ || ! jobs_.empty() || unopened() != nullptr || hungry(feed_); });
        if (stop_)
            return;
        // The takes, then the input's track, which is the first told, then PHONES, then the other decks'
        const Track* ahead = unopened();
        if (jobs_.empty() && hungry(feed_) && (ahead == nullptr || ahead != wanted_.data()))
        {
            const Feed f = feed_;
            lock.unlock();
            std::string error;
            try
            {
                error = fill(f);
            }
            catch (const std::bad_alloc&)
            {
                error = "Not enough memory for the track";
            }
            if (! error.empty() && ! stop_)
            {
                APP_LOG_WARN("direct", "track %u in PHONES: %s", static_cast<unsigned>(f.track.key.id), error.c_str());
                note(f.track, State::Failed);
            }
            lock.lock();
            if (! error.empty())
                feed_ = {}; // until it is asked for again
            continue;
        }
        Job job;
        const bool asked = ! jobs_.empty();
        if (asked)
        {
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        else if (ahead != nullptr)
            job.track = *ahead;
        else
            continue;
        lock.unlock();
        Result r;
        r.ticket = job.ticket;
        try
        {
            if (asked)
                r = perform(job);
            else
                (void)open(job.track, r.error);
        }
        catch (const std::bad_alloc&)
        {
            r.audio = {};
            r.error = "Not enough memory for the track";
        }
        const auto& key = job.track.key;
        if (! r.error.empty() && ! stop_)
            APP_LOG_WARN("direct", "track %u: %s", static_cast<unsigned>(key.id), r.error.c_str());
        note(job.track, r.error.empty() ? State::Ready : State::Failed);
        lock.lock();
        if (asked)
            results_.push_back(std::move(r));
    }
}
} // namespace app
