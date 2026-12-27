#include "link/Titles.h"

#include "base/Log.h"
#include "base/os/File.h"
#include "base/threads/Spawn.h"
#include "link/Nfs.h"

#include <algorithm>
#include <cstdio>

namespace prolink
{
namespace
{
constexpr std::size_t kLargestPdb = 64u << 20; // a library of tens of thousands of tracks
constexpr std::size_t kDrivesKept = 6;
constexpr std::size_t kWavesKept = 8;
constexpr std::chrono::seconds kFirstRetry{2};

// A local file whole, up to `limit` bytes. Empty when it does not read.
std::vector<std::uint8_t> readLocal(const std::string& path, std::size_t limit)
{
    const auto bytes = base::os::readFile(path, limit);
    if (! bytes)
        return {};
    const auto* p = reinterpret_cast<const std::uint8_t*>(bytes.value().data());
    return {p, p + bytes.value().size()};
}

std::chrono::steady_clock::duration retryAfter(int failures)
{
    return kFirstRetry * (1 << (failures - 1));
} // 2 s to a minute
} // namespace

Titles::~Titles()
{
    stop();
}

base::Result<void> Titles::start(const base::threads::ThreadMap& map)
{
    auto t = base::threads::spawn(map, base::threads::Role::Link, [this] { run(); }, "titles");
    if (! t)
        return base::Result<void>::failure(t.error().message, t.error().detail);
    thread_ = std::move(t.value());
    return {};
}

void Titles::stop() noexcept
{
    if (! thread_.joinable())
        return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    cancel_ = true;
    wake_.notify_all();
    thread_.join();
}

void Titles::want(base::os::Ipv4 own, const TrackKey& key)
{
    {
        std::lock_guard lock(mutex_);
        if (key == wanted_ && own == own_)
        {
            // A failed one is asked again now and then: the drive may answer later
            if (answer_.state != TitleAnswer::State::Failed || std::chrono::steady_clock::now() < retryAt_ ||
                titleAsked_)
                return;
            asked_ = titleAsked_ = true;
            wake_.notify_all();
            return;
        }
        failures_ = 0;
        wanted_ = key;
        own_ = own;
        asked_ = titleAsked_ = true;
        answer_ = {};
        answer_.key = key;
        answer_.state = key.id == 0 ? TitleAnswer::State::None : TitleAnswer::State::Reading;
    }
    wake_.notify_all();
}

TitleAnswer Titles::answer() const
{
    std::lock_guard lock(mutex_);
    return answer_;
}

void Titles::publish(TitleAnswer a)
{
    std::lock_guard lock(mutex_);
    if (! (a.key == wanted_)) // a newer track was asked for meanwhile
        return;
    if (a.state == TitleAnswer::State::Failed)
    {
        failures_ = std::min(failures_ + 1, 6);
        retryAt_ = std::chrono::steady_clock::now() + retryAfter(failures_);
    }
    answer_ = std::move(a);
}

void Titles::wantWaves(base::os::Ipv4 own, const std::array<TrackKey, kWaves>& keys)
{
    using S = TitleAnswer::State;
    bool wake = false;
    {
        std::lock_guard lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        if (! (own == waveOwn_))
            for (auto& j : waves_)
                j.answer.key = {}; // asked again from the new address
        waveOwn_ = own;
        for (std::size_t i = 0; i < keys.size(); ++i)
        {
            auto& j = waves_[i];
            if (keys[i] == j.answer.key)
            {
                if (j.answer.state == S::Failed && now >= j.retryAt)
                {
                    j.answer.state = S::Reading;
                    wake = true;
                }
                continue;
            }
            j = {};
            j.answer.key = keys[i];
            j.answer.state = keys[i].id == 0 ? S::None : S::Reading;
            wake = wake || keys[i].id != 0;
        }
        asked_ = asked_ || wake;
    }
    if (wake)
        wake_.notify_all();
}

WaveAnswer Titles::wave(int i) const
{
    std::lock_guard lock(mutex_);
    return i >= 0 && i < kWaves ? waves_[static_cast<std::size_t>(i)].answer : WaveAnswer{};
}

void Titles::publishWave(int i, const TrackKey& key, std::shared_ptr<const TrackWave> wave)
{
    std::lock_guard lock(mutex_);
    auto& j = waves_[static_cast<std::size_t>(i)];
    if (! (j.answer.key == key))
        return;
    j.answer.wave = std::move(wave);
    j.answer.state = j.answer.wave ? TitleAnswer::State::Found : TitleAnswer::State::Failed;
    if (! j.answer.wave)
    {
        j.failures = std::min(j.failures + 1, 6);
        j.retryAt = std::chrono::steady_clock::now() + retryAfter(j.failures);
    }
}

void Titles::run()
{
    for (;;)
    {
        base::os::Ipv4 own, waveOwn;
        TrackKey key;
        bool title = false;
        std::array<TrackKey, kWaves> waves{};
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || asked_; });
            if (stopping_)
                return;
            asked_ = false;
            title = std::exchange(titleAsked_, false);
            own = own_;
            key = wanted_;
            waveOwn = waveOwn_;
            for (std::size_t i = 0; i < waves.size(); ++i)
                if (waves_[i].answer.state == TitleAnswer::State::Reading)
                    waves[i] = waves_[i].answer.key;
        }
        if (title && key.id != 0) // the title first: it is on the screen
            lookUp(own, key);
        for (std::size_t i = 0; i < waves.size() && ! cancel_; ++i)
            if (waves[i].id != 0)
                readWave(waveOwn, static_cast<int>(i), waves[i]);
    }
}

const std::vector<std::uint8_t>* Titles::database(NfsClient& nfs, const TrackKey& key, std::string& error)
{
    auto file = nfs.open(key.slot, "PIONEER/rekordbox/export.pdb");
    if (! file)
    {
        error = file.error().message;
        APP_LOG_INFO("titles", "TITLE no database on %u.%u.%u.%u slot %d: %s", key.player[0], key.player[1],
                     key.player[2], key.player[3], key.slot, error.c_str());
        return nullptr;
    }
    auto& cached = cache_[{key.player, key.slot}];
    if (cached.pdb.empty() || cached.size != file.value().size || cached.mtime != file.value().mtime)
    {
        std::erase_if(waveCache_, [&](const auto& w)
                      { return std::get<0>(w.first) == key.player && std::get<1>(w.first) == key.slot; });
        auto data = nfs.read(file.value(), kLargestPdb);
        if (! data)
        {
            cache_.erase({key.player, key.slot});
            error = data.error().message;
            APP_LOG_INFO("titles", "TITLE database not read: %s", error.c_str());
            return nullptr;
        }
        cached = {file.value().size, file.value().mtime, std::move(data.value())};
        APP_LOG_INFO("titles", "TITLE read the database of %u.%u.%u.%u slot %d, %u bytes", key.player[0], key.player[1],
                     key.player[2], key.player[3], key.slot, cached.size);
        while (cache_.size() > kDrivesKept)
            for (auto it = cache_.begin(); it != cache_.end(); ++it)
                if (it->first != std::tuple{key.player, key.slot})
                {
                    cache_.erase(it);
                    break;
                }
    }
    return &cache_[{key.player, key.slot}].pdb;
}

void Titles::readWave(base::os::Ipv4 own, int i, const TrackKey& key)
{
    if (! benchAnalysis.empty())
    {
        auto wave = std::make_shared<TrackWave>();
        const bool read = readAnalysis(readLocal(benchAnalysis + "/ANLZ0000.DAT", kLargestAnalysis), 0, *wave) &&
                          readAnalysis(readLocal(benchAnalysis + "/ANLZ0000.EXT", kLargestAnalysis), 0, *wave);
        if (std::string track = benchAnalysis + "/track.wav"; base::os::MappedFile::open(track))
        {
            wave->file = std::move(track);
            wave->local = true;
        }
        APP_LOG_INFO("titles", "WAVE the bench's analysis for track %u: %zu columns, %zu beats",
                     static_cast<unsigned>(key.id), wave->columns.size(), wave->grid.size());
        publishWave(i, key, read && ! wave->columns.empty() ? std::move(wave) : nullptr);
        return;
    }
    NfsClient nfs(own, base::os::Ipv4{key.player}, portmapPort, &cancel_);
    std::string error;
    const auto* pdb = database(nfs, key, error);
    const std::tuple id{key.player, key.slot, key.id};
    if (const auto it = waveCache_.find(id); pdb != nullptr && it != waveCache_.end())
    {
        publishWave(i, key, it->second);
        return;
    }
    const auto track = pdb != nullptr ? findTrack(*pdb, key.id) : std::nullopt;
    auto wave = std::make_shared<TrackWave>();
    if (track)
        wave->file = track->file;
    // "/PIONEER/USBANLZ/P016/0000875E/ANLZ0000.DAT": the .DAT has the grid and the preview, the .EXT the detail
    std::string path = track ? track->analysis : std::string{};
    while (! path.empty() && path.front() == '/')
        path.erase(0, 1);
    const bool named = path.size() > 4 && path.compare(path.size() - 4, 4, ".DAT") == 0;
    bool read = false;
    for (const char* ext : {".DAT", ".EXT"})
    {
        if (! named || ! track || cancel_)
            break;
        path.replace(path.size() - 4, 4, ext);
        auto file = nfs.open(key.slot, path);
        auto data =
            file ? nfs.read(file.value(), kLargestAnalysis) : base::Result<std::vector<std::uint8_t>>::failure("");
        if (data && readAnalysis(data.value(), track->durationMs, *wave))
            read = true;
        else
            APP_LOG_INFO("titles", "WAVE %s not read: %s", path.c_str(),
                         file ? (data ? "not an analysis file" : data.error().message.c_str())
                              : file.error().message.c_str());
    }
    if (! read || wave->columns.empty())
    {
        APP_LOG_INFO("titles", "WAVE no waveform for track %u: %s", static_cast<unsigned>(key.id),
                     ! track ? (pdb ? "not in the database" : error.c_str())
                     : named ? "no analysis read"
                             : "no analysis file named");
        publishWave(i, key, nullptr);
        return;
    }
    APP_LOG_INFO("titles", "WAVE track %u: %zu columns%s, %zu beats", static_cast<unsigned>(key.id),
                 wave->columns.size(), wave->detailed ? " of detail" : " of preview", wave->grid.size());
    std::shared_ptr<const TrackWave> done = std::move(wave);
    if (waveCache_.size() >= kWavesKept)
        waveCache_.erase(waveCache_.begin());
    waveCache_[id] = done;
    publishWave(i, key, std::move(done));
}

void Titles::lookUp(base::os::Ipv4 own, const TrackKey& key)
{
    TitleAnswer a;
    a.key = key;
    a.state = TitleAnswer::State::Failed;
    NfsClient nfs(own, base::os::Ipv4{key.player}, portmapPort, &cancel_);
    const auto* pdb = database(nfs, key, a.error);
    if (pdb == nullptr)
    {
        publish(std::move(a));
        return;
    }
    if (auto text = findTrack(*pdb, key.id))
    {
        a.state = TitleAnswer::State::Found;
        a.text = std::move(*text);
    }
    else
        a.error = "The track is not in the drive's database";
    publish(std::move(a));
}
} // namespace prolink
