#include "app/Sessions.h"

#include "app/StemAudio.h"
#include "base/Log.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <sstream>
#include <string_view>
#include <utility>

namespace app
{
namespace
{
constexpr std::size_t kTakeBytes = 64 * 1024 * 1024; // the most of a take's file read

// "SESSION 0004" with `before` and `after` it
std::string numbered(std::string_view before, int number, std::string_view after)
{
    return std::string(before) + "SESSION " + sessionFolderName(number) + std::string(after);
}

// A pad as session.txt keeps it, its take in `file`
SavedPad saved(int pad, const PadTake& p, std::string file, bool split)
{
    return {pad, std::move(file), p.name, p.source, p.cutBeats, p.cutFramesPerBeat, p.controls, p.countBeats, split};
}
} // namespace

Sessions::Sessions(std::string folder, FileWriter& files, AudioPool& pool, std::uint32_t rate)
    : folder_(std::move(folder)), files_(files), pool_(pool), rate_(rate)
{
}

Sessions::~Sessions()
{
    stop({}, 0);
}

std::string Sessions::folderOf(int number) const
{
    return folder_ + "/" + sessionFolderName(number);
}

void Sessions::refresh()
{
    listFailed_ = false;
    if (available())
        files_.list(folder_, kSessionsTag);
}

std::string Sessions::progress() const
{
    if (state_ == State::Saving && (pending_.empty() || over_ == Over::Listing)) // what to write is not known yet
        return "SAVING";
    if (state_ == State::Saving)
        return "SAVING " + std::to_string(std::min(next_, pending_.size())) + "/" + std::to_string(pending_.size());
    if (state_ == State::Loading)
        return "LOADING " + std::to_string(next_) + "/" + std::to_string(filesToLoad());
    if (state_ == State::Removing)
        return numbered("DELETING ", number_, "");
    if (state_ == State::Renaming)
        return numbered("RENAMING ", number_, "");
    return {};
}

const SessionInfo* Sessions::info(int number) const
{
    const auto it = infos_.find(number);
    return it == infos_.end() ? nullptr : &it->second;
}

void Sessions::describeNext()
{
    const auto unknown = [this](int n) { return info(n) == nullptr && ! infoFailed(n); };
    const auto next = hasNumber(infoFirst_) && unknown(infoFirst_)
                          ? std::find(numbers_.begin(), numbers_.end(), infoFirst_)
                          : std::find_if(numbers_.begin(), numbers_.end(), unknown);
    allDescribed_ = next == numbers_.end();
    if (allDescribed_)
        return;
    describing_ = *next;
    files_.read(folderOf(*next) + "/" + kSessionText, kSessionInfoTag, kSessionTextBytes);
}

// What a save or a load told meanwhile is newer
void Sessions::described(const FileWriter::Result& r)
{
    const int n = std::exchange(describing_, 0);
    if (! hasNumber(n))
        return;
    if (r.ok)
        infos_.try_emplace(n, describeSession(r.data));
    else
    {
        APP_LOG_WARN("sessions", "INFO %s not read: %s", r.path.c_str(), r.error.c_str());
        unread_.insert(n);
    }
}

bool Sessions::rename(int number, std::string name)
{
    if (! available() || busy())
        note_ = "WAIT FOR THE LAST ONE";
    else if (! hasNumber(number))
        note_ = numbered("", number, " IS NOT THERE");
    else
    {
        state_ = State::Renaming;
        number_ = number;
        name_ = std::move(name);
        next_ = 0; // its session.txt is read, then written
        files_.read(folderOf(number) + "/" + kSessionText, kSessionsTag, kSessionTextBytes);
        waiting_ = true;
        return true;
    }
    return false;
}

void Sessions::renamed(const FileWriter::Result& r, std::uint32_t sent)
{
    const int format = r.ok && next_ == 0 ? parseSession(r.data).format : kSessionFormat;
    if (! r.ok || format < 1 || format > kSessionFormat) // a newer Rephrase's is left as it is
    {
        APP_LOG_WARN("sessions", "RENAME %s failed: %s", r.path.c_str(), r.error.c_str());
        stop(numbered("", number_, " NOT RENAMED"), sent);
    }
    else if (next_ == 0)
    {
        ++next_;
        infos_.insert_or_assign(number_, describeSession(r.data));
        files_.save(r.path, renamedSession(r.data, name_), kSessionsTag);
        waiting_ = true;
    }
    else
    {
        infos_[number_].name = name_;
        stop(numbered("RENAMED ", number_, ""), sent);
    }
}

int Sessions::nextNumber() const noexcept
{
    int highest = tried_;
    for (const int n : numbers_)
        highest = std::max(highest, n);
    return highest + 1;
}

void Sessions::setUsed(std::vector<int> numbers)
{
    used_ = std::move(numbers);
    order();
}

// Session `number` was saved or loaded: the first of the list from now on
void Sessions::use(int number)
{
    constexpr std::size_t kKept = 100; // the rest go by their numbers
    std::erase(used_, number);
    used_.push_back(number); // and to the front: GCC 13 misreads an insert there as a null dereference
    std::rotate(used_.begin(), used_.end() - 1, used_.end());
    used_.resize(std::min(used_.size(), kKept));
    order();
}

void Sessions::order()
{
    std::sort(numbers_.begin(), numbers_.end(), std::greater<>());
    auto next = numbers_.begin();
    for (const int n : used_)
        if (const auto at = std::find(next, numbers_.end(), n); at != numbers_.end())
        {
            std::rotate(next, at, at + 1);
            ++next;
        }
}

bool Sessions::hasNumber(int number) const noexcept
{
    return std::find(numbers_.begin(), numbers_.end(), number) != numbers_.end();
}

int Sessions::current() const noexcept
{
    return hasNumber(current_) ? current_ : 0;
}

bool Sessions::save(const Session& pads, const Snapshots& snapshots, int over, const Arrangement* arrangement)
{
    if (! available())
        note_ = "NO STICK TO SAVE TO";
    else if (listFailed_)
        note_ = "THE SESSIONS COULD NOT BE READ";
    else if (busy() || ! listed_)
        note_ = "WAIT FOR THE LAST ONE";
    else if (over != 0 && ! hasNumber(over))
        note_ = numbered("", over, " IS NOT THERE");
    else if (over == 0 && nextNumber() > kSessionsMax)
        note_ = "NO ROOM FOR MORE SESSIONS";
    else if (holdsNothing(pads, snapshots, arrangement))
        note_ = "NO TAKES TO SAVE";
    else
    {
        if (over == 0)
            tried_ = nextNumber();
        number_ = over == 0 ? tried_ : over;
        const auto* kept = over == 0 ? nullptr : info(over);
        name_ = kept != nullptr ? kept->name : std::string{};
        // Each take's file, written once however many pads, snapshots and changes have it
        const auto fileOf = [this](AudioPool::Handle asset, std::string name)
        {
            for (const auto& t : takesHere_)
                if (t.asset == asset)
                    return t.file;
            const bool split = pool_.stems(asset) != nullptr;
            takesHere_.push_back({asset, name, split});
            pool_.retain(asset);
            pending_.push_back({name, asset});
            if (split)
                for (int stem = 0; stem < engine::kStems; ++stem)
                {
                    pool_.retain(asset);
                    pending_.push_back({stemFileName(name, stem), asset, stem});
                }
            return name;
        };
        const auto split = [this](const PadTake& p) { return pool_.stems(p.asset) != nullptr; };
        for (std::size_t i = 0; i < pads.size(); ++i)
            if (const auto& p = pads[i]; ! p.empty())
            {
                const int pad = static_cast<int>(i);
                saved_.push_back(saved(pad, p, fileOf(p.asset, takeFileName(pad)), split(p)));
            }
        for (std::size_t n = 0; n < snapshots.size(); ++n)
        {
            if (snapshots[n] == nullptr)
                continue;
            const int index = static_cast<int>(n);
            SavedSnapshot snap{index, snapshots[n]->main, {}, snapshots[n]->loop};
            for (std::size_t i = 0; i < snapshots[n]->pads.size(); ++i)
                if (const auto& p = snapshots[n]->pads[i]; ! p.empty())
                {
                    const int pad = static_cast<int>(i);
                    snap.pads.push_back(saved(pad, p, fileOf(p.asset, snapshotFileName(index, pad)), split(p)));
                }
            savedSnapshots_.push_back(std::move(snap));
        }
        if (arrangement != nullptr)
        {
            savedArrangement_ = {arrangement->beats, arrangement->loop, {}, arrangement->events};
            for (const auto& t : arrangement->takes)
            {
                const int place = static_cast<int>(savedArrangement_.takes.size());
                savedArrangement_.takes.push_back(
                    saved(place, t, fileOf(t.asset, arrangementFileName(place)), split(t)));
            }
        }
        state_ = State::Saving;
        next_ = 0;
        if (over != 0)
        {
            over_ = Over::Listing;
            files_.list(folderOf(number_), kSessionsTag);
            waiting_ = true;
        }
        APP_LOG_INFO("sessions", "SAVE %ssession %d, %zu takes", over != 0 ? "over " : "", number_, takesHere_.size());
        return true;
    }
    return false;
}

bool Sessions::remove(int number)
{
    if (! available() || busy())
    {
        note_ = "WAIT FOR THE LAST ONE";
        return false;
    }
    if (! hasNumber(number)) // only a folder the list found
        return false;
    state_ = State::Removing;
    number_ = number;
    files_.removeFolder(folderOf(number), std::string(kSessionText), kSessionsTag);
    numbers_.erase(std::remove(numbers_.begin(), numbers_.end(), number), numbers_.end()); // back if it fails
    waiting_ = true;
    APP_LOG_INFO("sessions", "DELETE session %d", number);
    return true;
}

bool Sessions::load(int number)
{
    if (! available() || busy())
    {
        note_ = "WAIT FOR THE LAST ONE";
        return false;
    }
    state_ = State::Loading;
    number_ = number;
    next_ = 0;
    files_.read(folderOf(number) + "/" + kSessionText, kSessionsTag, kSessionTextBytes);
    waiting_ = true;
    APP_LOG_INFO("sessions", "LOAD session %d", number);
    return true;
}

void Sessions::frame(std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    for (FileWriter::Result r; files_.popResult(r, kSessionInfoTag);)
        described(r);
    for (FileWriter::Result r; files_.popResult(r, kSessionsTag);)
        result(r, sent, freeMemory);
    if (state_ == State::Saving && ! waiting_)
        saveNext(sent);
    if (! busy() && describing_ == 0 && ! allDescribed_)
        describeNext();
}

bool Sessions::allThere(const TakeFile& take, const std::vector<Listed>& files) const
{
    const auto there = [&files, bytes = wavSize(pool_.length(take.asset))](const std::string& name)
    {
        return std::any_of(files.begin(), files.end(),
                           [&](const Listed& f) { return f.bytes == bytes && sameFileName(f.name, name); });
    };
    if (! there(take.file))
        return false;
    for (int stem = 0; take.split && stem < engine::kStems; ++stem)
        if (! there(stemFileName(take.file, stem)))
            return false;
    return true;
}

bool Sessions::saveBeside(const FileWriter::Result& listing, std::uint32_t sent)
{
    std::vector<Listed> takes;
    std::vector<int> versions;
    bool session = false;
    std::istringstream in(listing.data);
    std::size_t at = 0;
    for (std::string name; std::getline(in, name); ++at)
        if (isSessionText(name))
            session = true;
        else if (const int v = takeFileVersion(name); v > 0)
        {
            oldFiles_.push_back(name);
            takes.push_back({name, at < listing.sizes.size() ? listing.sizes[at] : 0});
            versions.push_back(v);
        }
    if (! session)
        return false;
    int version = 1;
    while (std::find(versions.begin(), versions.end(), version) != versions.end())
        ++version;
    std::map<std::string, std::string> renamed; // each take's file, by the name it would have in a new session
    for (auto& t : takesHere_)
    {
        const auto same = std::find_if(onStick_.begin(), onStick_.end(),
                                       [&t](const TakeFile& on) { return on.asset == t.asset && on.split == t.split; });
        const bool stays = onStickOf_ == number_ && same != onStick_.end() && allThere(*same, takes);
        std::string file = stays ? same->file : versionedFileName(t.file, version);
        if (stays)
        {
            std::erase_if(oldFiles_,
                          [&](const std::string& old)
                          {
                              if (sameFileName(old, file))
                                  return true;
                              for (int stem = 0; t.split && stem < engine::kStems; ++stem)
                                  if (sameFileName(old, stemFileName(file, stem)))
                                      return true;
                              return false;
                          });
            std::erase_if(pending_,
                          [&](const Pending& p)
                          {
                              if (p.asset == t.asset)
                                  pool_.release(p.asset, sent);
                              return p.asset == t.asset;
                          });
        }
        renamed.emplace(t.file, file);
        t.file = std::move(file);
    }
    for (auto& p : pending_)
        p.file = versionedFileName(p.file, version);
    for (auto& p : saved_)
        p.file = renamed.at(p.file);
    for (auto& s : savedSnapshots_)
        for (auto& p : s.pads)
            p.file = renamed.at(p.file);
    for (auto& t : savedArrangement_.takes)
        t.file = renamed.at(t.file);
    APP_LOG_INFO("sessions", "SAVE writes %zu files", pending_.size());
    return true;
}

// One file a turn: each take, then session.txt, which makes it a session. Saved over an old one, the old takes go
// last.
void Sessions::saveNext(std::uint32_t sent)
{
    const std::string folder = folderOf(number_);
    if (next_ < pending_.size())
    {
        auto& p = pending_[next_];
        const std::uint32_t length = pool_.length(p.asset);
        const float* audio = pool_.frames(p.asset);
        if (p.stem >= 0)
        {
            frames_.resize(2 * static_cast<std::size_t>(length));
            takeStem(pool_.stems(p.asset), p.stem, frames_.data(), length);
            audio = frames_.data();
        }
        const std::string bytes = wavBytes(audio, length, rate_);
        pool_.release(p.asset, sent);
        p.asset = {};
        files_.savePart(folder + "/" + p.file, bytes, kSessionsTag, next_ == 0 && over_ == Over::No);
    }
    else if (next_ == pending_.size())
        files_.save(folder + "/" + kSessionText, sessionText(saved_, savedSnapshots_, name_, savedArrangement_),
                    kSessionsTag, next_ == 0 && over_ == Over::No);
    else if (over_ == Over::Writing && ! oldFiles_.empty())
    {
        over_ = Over::Cleaning;
        files_.removeFiles(folder, oldFiles_, kSessionsTag);
        waiting_ = true;
        return;
    }
    else
    {
        if (! hasNumber(number_))
            numbers_.push_back(number_);
        current_ = savedNumber_ = onStickOf_ = number_;
        onStick_ = std::move(takesHere_);
        use(number_);
        infos_.insert_or_assign(number_, sessionInfo(name_, saved_));
        stop(numbered("SAVED ", number_, ""), sent);
        return;
    }
    ++next_;
    waiting_ = true;
}

void Sessions::loadNext()
{
    std::string file;
    if (next_ < takeFiles_.size())
        file = takeFiles_[next_];
    else
    {
        const auto& s = stemFiles_[next_ - takeFiles_.size()];
        file = stemFileName(takeFiles_[s.take], s.stem);
    }
    files_.read(folderOf(number_) + "/" + file, kSessionsTag, kTakeBytes);
    waiting_ = true;
}

void Sessions::loadOn(std::uint32_t sent)
{
    if (next_ < filesToLoad())
        loadNext();
    else
        loadedWhole(sent);
}

void Sessions::result(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    if (r.path == folder_) // the list
    {
        numbers_.clear();
        unread_.clear();
        allDescribed_ = false;
        for (std::size_t at = 0; at < r.data.size();)
        {
            const auto end = std::min(r.data.find('\n', at), r.data.size());
            if (const int n = sessionNumber(std::string_view(r.data).substr(at, end - at)); n > 0)
                numbers_.push_back(n);
            at = end + 1;
        }
        order();
        listed_ = r.ok;
        listFailed_ = ! r.ok;
        if (! r.ok)
            APP_LOG_WARN("sessions", "SESSIONS not listed: %s", r.error.c_str());
        return;
    }
    if (! waiting_)
        return;
    waiting_ = false;
    if (state_ == State::Removing)
    {
        if (r.ok)
        {
            infos_.erase(number_);
            std::erase(used_, number_);
        }
        else
        {
            numbers_.push_back(number_);
            order();
            APP_LOG_WARN("sessions", "DELETE %s failed: %s", r.path.c_str(), r.error.c_str());
        }
        stop(numbered("", number_, r.ok ? " DELETED" : " NOT DELETED"), sent);
        return;
    }
    if (state_ == State::Renaming)
    {
        renamed(r, sent);
        return;
    }
    if (state_ == State::Saving)
    {
        if (over_ == Over::Undoing)
            stop(numbered("", number_, " NOT SAVED"), sent);
        else if (! r.ok && over_ == Over::Cleaning) // the new session is whole, and the next save over it tries again
            APP_LOG_WARN("sessions", "SAVE left old files in %s: %s", r.path.c_str(), r.error.c_str());
        else if (r.ok && over_ == Over::Listing)
        {
            if (saveBeside(r, sent))
                over_ = Over::Writing;
            else
            {
                APP_LOG_WARN("sessions", "SAVE over %s: no %s there", r.path.c_str(), kSessionText);
                stop(numbered("", number_, " NOT SAVED"), sent);
            }
        }
        else if (! r.ok)
        {
            APP_LOG_WARN("sessions", "SAVE %s failed: %s", r.path.c_str(), r.error.c_str());
            if (over_ == Over::Writing && next_ <= pending_.size()) // a take: the old session.txt names none of these
            {
                std::vector<std::string> written;
                for (const auto& p : pending_)
                {
                    written.push_back(p.file);
                    written.push_back(p.file + kNewSuffix);
                }
                over_ = Over::Undoing;
                files_.removeFiles(folderOf(number_), written, kSessionsTag);
                waiting_ = true;
            }
            else
                stop(numbered("", number_, " NOT SAVED"), sent);
        }
        return;
    }
    if (state_ != State::Loading)
        return;
    if (! takeFiles_.empty() && next_ >= takeFiles_.size())
    {
        loadedStem(r, sent, freeMemory);
        return;
    }
    if (! r.ok)
    {
        APP_LOG_WARN("sessions", "LOAD %s failed: %s", r.path.c_str(), r.error.c_str());
        stop(numbered("", number_, " COULD NOT BE READ"), sent);
        return;
    }
    if (takeFiles_.empty()) // session.txt
    {
        auto s = parseSession(r.data);
        whole_ = s.whole;
        const auto add = [this](const SavedPad& p)
        {
            if (std::find(takeFiles_.begin(), takeFiles_.end(), p.file) != takeFiles_.end())
                return;
            if (p.split)
                for (int stem = 0; stem < engine::kStems; ++stem)
                    stemFiles_.push_back({takeFiles_.size(), stem});
            takeFiles_.push_back(p.file);
        };
        std::for_each(s.pads.begin(), s.pads.end(), add);
        for (const auto& snap : s.snapshots)
            std::for_each(snap.pads.begin(), snap.pads.end(), add);
        std::for_each(s.arrangement.takes.begin(), s.arrangement.takes.end(), add);
        if (s.format > kSessionFormat)
            stop(numbered("", number_, " IS FROM A NEWER REPHRASE"), sent);
        else if (s.format == 0)
            stop(numbered("", number_, " COULD NOT BE READ"), sent);
        else if (takeFiles_.empty() && s.snapshots.empty())
            stop(numbered("", number_, " HAS NO TAKES"), sent);
        else
        {
            infos_.insert_or_assign(number_, sessionInfo(std::move(s.name), s.pads));
            saved_ = std::move(s.pads);
            savedSnapshots_ = std::move(s.snapshots);
            savedArrangement_ = std::move(s.arrangement);
            if (takeFiles_.empty()) // only empty snapshots
                loadedWhole(sent);
            else
                loadNext();
        }
        return;
    }
    loadedTake(r, sent, freeMemory);
}

void Sessions::loadedTake(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    std::uint32_t rate = 0;
    if (! readWav(std::as_bytes(std::span(r.data)), frames_, rate) || rate != rate_)
    {
        APP_LOG_WARN("sessions", "LOAD %s: not a take at %u Hz", r.path.c_str(), rate_);
        stop(numbered("", number_, " COULD NOT BE READ"), sent);
        return;
    }
    r.data = {};
    const auto frames = static_cast<std::uint32_t>(frames_.size() / 2);
    AudioPool::Handle h = pool_.add(frames_.data(), frames);
    while (! h.valid() && freeMemory())
        h = pool_.add(frames_.data(), frames);
    if (! h.valid())
    {
        stop(numbered("NOT ENOUGH MEMORY FOR ", number_, ""), sent);
        return;
    }
    takesRead_.push_back(h);
    ++next_;
    loadOn(sent);
}

void Sessions::loadedStem(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    const auto at = stemFiles_[next_ - takeFiles_.size()];
    const auto take = takesRead_[at.take];
    const std::uint32_t length = pool_.length(take);
    if (at.stem == 0)
    {
        bool room = pool_.fits(AudioPool::stemBytes(length));
        while (! room && freeMemory())
            room = pool_.fits(AudioPool::stemBytes(length));
        stemsRead_ = room ? makeStems(length) : nullptr;
        if (stemsRead_ == nullptr)
        {
            stop(numbered("NOT ENOUGH MEMORY FOR ", number_, ""), sent);
            return;
        }
    }
    std::uint32_t rate = 0;
    const auto samples = wavSamples(std::as_bytes(std::span(r.data)), rate);
    if (! r.ok || rate != rate_ || ! putStem(stemsRead_.get(), at.stem, samples, length))
    {
        APP_LOG_WARN("sessions", "LOAD %s: not a stem of its take, which is left whole", r.path.c_str());
        whole_ = false;
        stemsRead_.reset();
        next_ += static_cast<std::size_t>(engine::kStems - at.stem); // the take's others are not read
        loadOn(sent);
        return;
    }
    r.data = {};
    if (at.stem == engine::kStems - 1 && ! pool_.attachStems(take, std::move(stemsRead_)))
    {
        stop(numbered("NOT ENOUGH MEMORY FOR ", number_, ""), sent);
        return;
    }
    ++next_;
    loadOn(sent);
}

// Each pad, snapshot and arranged take with a reference of its own to its take, the reads' let go
void Sessions::loadedWhole(std::uint32_t sent)
{
    const auto takeOf = [this](const SavedPad& pad) -> PadTake
    {
        const auto at = std::find(takeFiles_.begin(), takeFiles_.end(), pad.file) - takeFiles_.begin();
        const auto h = takesRead_.at(static_cast<std::size_t>(at));
        pool_.retain(h);
        const std::uint32_t length = pool_.length(h);
        double framesPerBeat = pad.cutFramesPerBeat;
        if (! engine::timingFits(length, pad.cutBeats, framesPerBeat)) // damaged: its audio says
        {
            framesPerBeat = static_cast<double>(length) / pad.cutBeats;
            APP_LOG_WARN("sessions", "LOAD %s: its tempo is not its audio's, now %.1f frames a beat", pad.file.c_str(),
                         framesPerBeat);
        }
        auto controls = pad.controls;
        if (pool_.stems(h) == nullptr)
            controls.stems = engine::kAllStems; // its stems did not come, and a later split starts whole
        return {h, 0, pad.cutBeats, framesPerBeat, controls, pad.countBeats, pad.name, pad.source};
    };
    const auto put = [&takeOf](const std::vector<SavedPad>& from, Session& to)
    {
        for (const auto& pad : from)
            to.at(static_cast<std::size_t>(pad.pad)) = takeOf(pad);
    };
    loaded_.emplace();
    put(saved_, loaded_->pads);
    for (const auto& snap : savedSnapshots_)
    {
        Snapshot s;
        s.main = snap.main;
        s.loop = snap.loop;
        put(snap.pads, s.pads);
        loaded_->snapshots.at(static_cast<std::size_t>(snap.index)) = std::make_shared<const Snapshot>(std::move(s));
    }
    auto& arranged = loaded_->arrangement;
    arranged.beats = savedArrangement_.beats;
    arranged.loop = savedArrangement_.loop;
    for (const auto& t : savedArrangement_.takes)
        arranged.takes.push_back(takeOf(t));
    for (auto e : savedArrangement_.events) // a take left out moved those after it
    {
        const auto& from = savedArrangement_.takes;
        e.take = static_cast<int>(
            std::find_if(from.begin(), from.end(), [&e](const SavedPad& t) { return t.pad == e.take; }) - from.begin());
        if (pool_.stems(arranged.takes.at(static_cast<std::size_t>(e.take)).asset) == nullptr)
            e.controls.stems = engine::kAllStems; // as its take's
        arranged.events.push_back(e);
    }
    onStick_.clear();
    onStickOf_ = number_;
    for (std::size_t i = 0; i < takesRead_.size(); ++i)
    {
        const bool split =
            std::any_of(stemFiles_.begin(), stemFiles_.end(), [i](const StemFile& s) { return s.take == i; });
        if (split == (pool_.stems(takesRead_[i]) != nullptr)) // else its stems did not come
            onStick_.push_back({takesRead_[i], takeFiles_[i], split});
    }
    for (const auto h : takesRead_)
        pool_.release(h, sent);
    takesRead_.clear();
    takeFiles_.clear();
    stemFiles_.clear();
    saved_.clear();
    savedSnapshots_.clear();
    savedArrangement_ = {};
    frames_ = {};
    state_ = State::Idle; // loaded_ waits for Home
    APP_LOG_INFO("sessions", "LOAD session %d read", number_);
}

void Sessions::dropLoaded(std::uint32_t sent)
{
    if (! loaded_)
        return;
    const auto release = [this, sent](const Session& pads)
    {
        for (const auto& p : pads)
            if (! p.empty())
                pool_.release(p.asset, sent);
    };
    release(loaded_->pads);
    for (const auto& s : loaded_->snapshots)
        if (s != nullptr)
            release(s->pads);
    for (const auto& t : loaded_->arrangement.takes)
        pool_.release(t.asset, sent);
    loaded_.reset();
}

void Sessions::stop(std::string note, std::uint32_t sent)
{
    for (const auto& p : pending_)
        if (p.asset.valid())
            pool_.release(p.asset, sent);
    pending_.clear();
    takesHere_.clear();
    for (const auto h : takesRead_)
        pool_.release(h, sent);
    takesRead_.clear();
    takeFiles_.clear();
    stemFiles_.clear();
    stemsRead_.reset();
    saved_.clear();
    savedSnapshots_.clear();
    savedArrangement_ = {};
    dropLoaded(sent);
    frames_ = {};
    state_ = State::Idle;
    waiting_ = false;
    over_ = Over::No;
    oldFiles_.clear();
    next_ = 0;
    if (! note.empty())
    {
        APP_LOG_INFO("sessions", "%s", note.c_str());
        note_ = std::move(note);
    }
}
} // namespace app
