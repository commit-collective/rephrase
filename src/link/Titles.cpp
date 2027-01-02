#include "link/Titles.h"

#include "base/Log.h"
#include "base/os/File.h"
#include "base/threads/Spawn.h"
#include "link/Nfs.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <new>
#include <optional>
#include <utility>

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

constexpr int kRechecks = 6; // tries for a drive that was put in

std::chrono::steady_clock::duration retryAfter(int failures)
{
    return kFirstRetry * (1 << (failures - 1));
} // 2 s to a minute

std::string nameOf(const Drive& d)
{
    if (d == kOwnStick)
        return "this unit's stick";
    char text[48];
    std::snprintf(text, sizeof text, "%u.%u.%u.%u slot %d", d.player[0], d.player[1], d.player[2], d.player[3], d.slot);
    return text;
}
} // namespace

// The files of one drive: a player's over NFS, or this unit's stick from the disk.
class DriveFiles
{
public:
    DriveFiles(base::os::Ipv4 own, const Drive& drive, std::uint16_t port, const std::string& stick,
               const std::atomic<bool>* cancel)
    {
        if (drive == kOwnStick)
            stick_ = stick;
        else
            nfs_.emplace(own, base::os::Ipv4{drive.player}, port, cancel);
        slot_ = drive.slot;
    }
    struct File
    {
        NfsClient::File remote; // size and mtime are zero for the stick, which stays as it is while the app runs
        std::string path;
    };
    base::Result<File> open(const std::string& path)
    {
        if (! nfs_)
        {
            std::error_code ec;
            if (stick_.empty() || ! std::filesystem::is_regular_file(stick_ + "/" + path, ec))
                return base::Result<File>::failure(stick_.empty() ? "no stick" : "not on the stick");
            return File{{}, stick_ + "/" + path};
        }
        auto file = nfs_->open(slot_, path);
        if (! file)
            return base::Result<File>::failure(file.error().message, file.error().detail);
        return File{file.value(), path};
    }
    base::Result<std::vector<std::uint8_t>> read(const File& file, std::size_t limit)
    {
        if (nfs_)
            return nfs_->read(file.remote, limit);
        auto data = readLocal(file.path, limit);
        if (data.empty())
            return base::Result<std::vector<std::uint8_t>>::failure("The file does not read");
        return data;
    }

private:
    std::optional<NfsClient> nfs_;
    std::string stick_;
    int slot_ = 0;
};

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
    if (a.state == TitleAnswer::State::Failed && cancel_) // it gave way to a more wanted read, and is next again
    {
        asked_ = titleAsked_ = true;
        return;
    }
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
                j = {}; // asked again from the new address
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
            if (i == kListedWave && keys[i].id != 0) // nor does a track picked by hand
                cancel_ = cancel_ || ! (read_ == keys[i].drive());
        }
        for (auto& r : rechecks_)
            if (! r.due && r.failures > 0 && now >= r.retryAt)
                r.due = wake = true;
        asked_ = asked_ || wake;
    }
    if (wake)
        wake_.notify_all();
}

void Titles::wantList(base::os::Ipv4 own, const Drive& drive)
{
    {
        std::lock_guard lock(mutex_);
        if (! (drive == list_.drive))
            list_ = {};
        list_.drive = drive;
        list_.state = TitleAnswer::State::Reading;
        listOwn_ = own;
        listAsked_ = asked_ = true;
        cancel_ = cancel_ || ! (read_ == drive); // its page waits for no other drive
    }
    wake_.notify_all();
}

void Titles::recheck(const Drive& drive)
{
    {
        std::lock_guard lock(mutex_);
        const bool kept = (answer_.key.id != 0 && answer_.key.drive() == drive) ||
                          std::any_of(waves_.begin(), waves_.end(), [&](const WaveJob& j)
                                      { return j.answer.key.id != 0 && j.answer.key.drive() == drive; });
        if (! kept)
            return;
        std::erase_if(rechecks_, [&](const Recheck& r) { return r.drive == drive; });
        rechecks_.push_back({.drive = drive});
        asked_ = true;
    }
    wake_.notify_all();
}

ListAnswer Titles::list() const
{
    std::lock_guard lock(mutex_);
    return list_;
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
    if (! (j.answer.key == key) ||
        (wave == nullptr && cancel_)) // the latter gave way to another read, and is next again
        return;
    j.answer.wave = std::move(wave);
    j.answer.state = j.answer.wave ? TitleAnswer::State::Found : TitleAnswer::State::Failed;
    if (! j.answer.wave)
    {
        j.failures = std::min(j.failures + 1, 6);
        j.retryAt = std::chrono::steady_clock::now() + retryAfter(j.failures);
    }
}

// One read at a time, the most wanted first: a drive that does not answer holds up what is asked meanwhile only once
void Titles::run()
{
    for (;;)
    {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return stopping_ || asked_; });
        if (stopping_)
            return;
        cancel_ = false;
        if (std::exchange(listAsked_, false)) // its page is open
        {
            const auto own = listOwn_;
            const Drive drive = read_ = list_.drive;
            lock.unlock();
            readList(own, drive);
            continue;
        }
        const auto reading = [this](int i)
        { return waves_[static_cast<std::size_t>(i)].answer.state == TitleAnswer::State::Reading; };
        int wave = reading(kListedWave) ? kListedWave : -1; // picked by hand
        if (const auto it = std::find_if(rechecks_.begin(), rechecks_.end(), [](const Recheck& r) { return r.due; });
            wave < 0 && it != rechecks_.end())
        {
            const auto own = waveOwn_;
            const Drive drive = read_ = it->drive;
            it->due = false;
            lock.unlock();
            readAgain(own, drive);
            continue;
        }
        for (int i = 0; wave < 0 && i < kDeckWaves; ++i) // no take without the input deck's
            if (reading(i) && waves_[static_cast<std::size_t>(i)].answer.key == wanted_)
                wave = i;
        if (wave < 0 && std::exchange(titleAsked_, false))
        {
            const auto own = own_;
            const TrackKey key = wanted_;
            read_ = key.drive();
            lock.unlock();
            if (key.id != 0)
                lookUp(own, key);
            continue;
        }
        for (int i = 0; wave < 0 && i < kDeckWaves; ++i)
            if (reading(i))
                wave = i;
        if (wave < 0)
        {
            asked_ = false;
            continue;
        }
        const auto own = waveOwn_;
        const TrackKey key = waves_[static_cast<std::size_t>(wave)].answer.key;
        read_ = key.drive();
        lock.unlock();
        readWave(own, wave, key);
    }
}

// What was read of the drive that was there, when the tracks with its numbers are others on this one. A bench's
// tracks are on no drive.
void Titles::dropSwapped(const Drive& drive, const std::vector<std::uint8_t>& pdb)
{
    using S = TitleAnswer::State;
    if (! benchAnalysis.empty())
        return;
    std::lock_guard lock(mutex_);
    for (std::size_t i = 0; i < waves_.size(); ++i)
    {
        auto& a = waves_[i].answer;
        if (a.state != S::Found || ! (a.key.drive() == drive))
            continue;
        const auto track = findTrack(pdb, a.key.id);
        if (track && ! track->file.empty() && track->file == a.wave->file)
            continue;
        APP_LOG_INFO("titles", "WAVE track %u is of another drive", static_cast<unsigned>(a.key.id));
        a.wave = nullptr;
        a.gone = i == kListedWave;
        a.state = a.gone ? S::None : S::Reading;
        asked_ = true;
    }
    if (answer_.state == S::Found && answer_.key.drive() == drive)
        asked_ = titleAsked_ = true;
}

void Titles::readAgain(base::os::Ipv4 own, const Drive& drive)
{
    DriveFiles files(own, drive, portmapPort, stick, &cancel_);
    std::string error;
    const bool read = database(files, drive, error) != nullptr;
    std::lock_guard lock(mutex_);
    const auto it =
        std::find_if(rechecks_.begin(), rechecks_.end(), [&](const Recheck& r) { return r.drive == drive; });
    if (it == rechecks_.end() || it->due) // put in once more meanwhile
        return;
    if (! read && cancel_) // it gave way to a more wanted read, and is next again
        it->due = asked_ = true;
    else if (read || ++it->failures > kRechecks)
        rechecks_.erase(it);
    else
        it->retryAt = std::chrono::steady_clock::now() + retryAfter(it->failures);
}

const std::vector<std::uint8_t>* Titles::database(DriveFiles& files, const Drive& drive, std::string& error)
{
    const std::tuple place{drive.player, drive.slot};
    auto file = files.open("PIONEER/rekordbox/export.pdb");
    if (! file)
    {
        error = file.error().message;
        APP_LOG_INFO("titles", "TITLE no database on %s: %s", nameOf(drive).c_str(), error.c_str());
        return nullptr;
    }
    auto& cached = cache_[place];
    if (const auto& now = file.value().remote;
        cached.pdb.empty() || cached.size != now.size || cached.mtime != now.mtime)
    {
        std::erase_if(waveCache_, [&](const auto& w)
                      { return std::get<0>(w.first) == drive.player && std::get<1>(w.first) == drive.slot; });
        auto data = files.read(file.value(), kLargestPdb);
        if (! data)
        {
            cache_.erase(place);
            error = data.error().message;
            APP_LOG_INFO("titles", "TITLE database not read: %s", error.c_str());
            return nullptr;
        }
        cached = {now.size, now.mtime, std::move(data.value())};
        APP_LOG_INFO("titles", "TITLE read the database of %s, %zu bytes", nameOf(drive).c_str(), cached.pdb.size());
        dropSwapped(drive, cached.pdb);
        while (cache_.size() > kDrivesKept)
            for (auto it = cache_.begin(); it != cache_.end(); ++it)
                if (it->first != place)
                {
                    cache_.erase(it);
                    break;
                }
    }
    return &cache_[place].pdb;
}

void Titles::readList(base::os::Ipv4 own, const Drive& drive)
{
    DriveFiles files(own, drive, portmapPort, stick, &cancel_);
    ListAnswer a;
    a.drive = drive;
    a.state = TitleAnswer::State::Failed;
    if (const auto* pdb = database(files, drive, a.error))
        try
        {
            auto listing = std::make_shared<const Listing>(listTracks(*pdb));
            APP_LOG_INFO("titles", "LIST %s: %zu tracks, %zu playlists", nameOf(drive).c_str(), listing->tracks.size(),
                         listing->playlists.size());
            a.state = TitleAnswer::State::Found;
            a.listing = std::move(listing);
        }
        catch (const std::bad_alloc&)
        {
            a.error = "Not enough memory for the library";
            APP_LOG_WARN("titles", "LIST %s: not enough memory", nameOf(drive).c_str());
        }
    std::lock_guard lock(mutex_);
    if (a.drive == list_.drive) // else another drive was asked for meanwhile
        list_ = std::move(a);
}

void Titles::readWave(base::os::Ipv4 own, int i, const TrackKey& key)
{
    if (! benchAnalysis.empty() && ! key.own())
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
    DriveFiles files(own, key.drive(), portmapPort, stick, &cancel_);
    std::string error;
    const auto* pdb = database(files, key.drive(), error);
    const std::tuple id{key.player, key.slot, key.id};
    if (const auto it = waveCache_.find(id); pdb != nullptr && it != waveCache_.end())
    {
        publishWave(i, key, it->second);
        return;
    }
    const auto track = pdb != nullptr ? findTrack(*pdb, key.id) : std::nullopt;
    auto wave = std::make_shared<TrackWave>();
    if (track)
        wave->file = key.own() && ! track->file.empty() ? stick + track->file : track->file;
    wave->local = key.own();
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
        auto file = files.open(path);
        auto data =
            file ? files.read(file.value(), kLargestAnalysis) : base::Result<std::vector<std::uint8_t>>::failure("");
        if (data && readAnalysis(data.value(), track->durationMs, *wave))
            read = true;
        else
            APP_LOG_INFO("titles", "WAVE %s not read: %s", path.c_str(),
                         file ? (data ? "not an analysis file" : data.error().message.c_str())
                              : file.error().message.c_str());
    }
    if (cancel_) // it may miss its detail
    {
        publishWave(i, key, nullptr);
        return;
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
    DriveFiles files(own, key.drive(), portmapPort, stick, &cancel_);
    const auto* pdb = database(files, key.drive(), a.error);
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
