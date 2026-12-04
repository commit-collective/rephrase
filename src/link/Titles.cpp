#include "link/Titles.h"

#include "base/Log.h"
#include "base/threads/Spawn.h"
#include "link/Nfs.h"

#include <algorithm>

namespace prolink
{
namespace
{
constexpr std::size_t kLargestPdb = 64u << 20; // a library of tens of thousands of tracks
constexpr std::size_t kDrivesKept = 6;
constexpr std::chrono::seconds kFirstRetry {2};
} // namespace

Titles::~Titles() { stop(); }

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
            if (answer_.state != TitleAnswer::State::Failed || std::chrono::steady_clock::now() < retryAt_ || asked_)
                return;
            asked_ = true;
            wake_.notify_all();
            return;
        }
        failures_ = 0;
        wanted_ = key;
        own_ = own;
        asked_ = true;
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
        retryAt_ = std::chrono::steady_clock::now() + kFirstRetry * (1 << (failures_ - 1)); // 2 s to a minute
    }
    answer_ = std::move(a);
}

void Titles::run()
{
    for (;;)
    {
        base::os::Ipv4 own;
        TrackKey key;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || asked_; });
            if (stopping_)
                return;
            asked_ = false;
            own = own_;
            key = wanted_;
        }
        if (key.id != 0)
            lookUp(own, key);
    }
}

void Titles::lookUp(base::os::Ipv4 own, const TrackKey& key)
{
    TitleAnswer a;
    a.key = key;
    a.state = TitleAnswer::State::Failed;
    NfsClient nfs(own, base::os::Ipv4 {key.player}, portmapPort, &cancel_);
    auto file = nfs.open(key.slot, "PIONEER/rekordbox/export.pdb");
    if (! file)
    {
        a.error = file.error().message;
        APP_LOG_INFO("titles", "TITLE no database on %u.%u.%u.%u slot %d: %s", key.player[0], key.player[1],
                     key.player[2], key.player[3], key.slot, a.error.c_str());
        publish(std::move(a));
        return;
    }
    auto& cached = cache_[{key.player, key.slot}];
    if (cached.pdb.empty() || cached.size != file.value().size || cached.mtime != file.value().mtime)
    {
        auto data = nfs.read(file.value(), kLargestPdb);
        if (! data)
        {
            cache_.erase({key.player, key.slot});
            a.error = data.error().message;
            APP_LOG_INFO("titles", "TITLE database not read: %s", a.error.c_str());
            publish(std::move(a));
            return;
        }
        cached = {file.value().size, file.value().mtime, std::move(data.value())};
        APP_LOG_INFO("titles", "TITLE read the database of %u.%u.%u.%u slot %d, %u bytes", key.player[0],
                     key.player[1], key.player[2], key.player[3], key.slot, cached.size);
        while (cache_.size() > kDrivesKept)
            for (auto it = cache_.begin(); it != cache_.end(); ++it)
                if (it->first != std::tuple {key.player, key.slot})
                {
                    cache_.erase(it);
                    break;
                }
    }
    if (auto text = findTrack(cached.pdb, key.id))
    {
        a.state = TitleAnswer::State::Found;
        a.text = std::move(*text);
    }
    else
        a.error = "The track is not in the drive's database";
    publish(std::move(a));
}
} // namespace prolink
