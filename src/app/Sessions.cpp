#include "app/Sessions.h"

#include "base/Log.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <utility>

namespace app
{
namespace
{
constexpr int kTag = 1;                              // the sessions' jobs on the file thread
constexpr std::size_t kTextBytes = 64 * 1024;        // the most of a session.txt read
constexpr std::size_t kTakeBytes = 64 * 1024 * 1024; // the most of a take's file read

// "SESSION 0004" with `before` and `after` it
std::string numbered(std::string_view before, int number, std::string_view after)
{
    return std::string(before) + "SESSION " + sessionFolderName(number) + std::string(after);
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
        files_.list(folder_, kTag);
}

std::string Sessions::progress() const
{
    if (state_ == State::Saving)
        return "SAVING " + std::to_string(std::min(next_, pending_.size())) + "/" + std::to_string(pending_.size());
    if (state_ == State::Loading)
        return "LOADING " + std::to_string(next_) + "/" + std::to_string(saved_.size());
    return {};
}

bool Sessions::save(const Session& pads)
{
    if (! available())
        note_ = "NO STICK TO SAVE TO";
    else if (listFailed_)
        note_ = "THE SESSIONS COULD NOT BE READ";
    else if (busy() || ! listed_)
        note_ = "WAIT FOR THE LAST ONE";
    else if (std::max(numbers_.empty() ? 0 : numbers_.front(), tried_) >= kSessionsMax)
        note_ = "NO ROOM FOR MORE SESSIONS";
    else if (std::all_of(pads.begin(), pads.end(), [](const PadTake& p) { return p.empty(); }))
        note_ = "NO TAKES TO SAVE";
    else
    {
        number_ = tried_ = std::max(numbers_.empty() ? 0 : numbers_.front(), tried_) + 1;
        for (std::size_t i = 0; i < pads.size(); ++i)
        {
            const auto& p = pads[i];
            if (p.empty())
                continue;
            pool_.retain(p.asset);
            const int pad = static_cast<int>(i);
            pending_.push_back({pad, p.asset});
            saved_.push_back(
                {pad, takeFileName(pad), p.name, p.source, p.cutBeats, p.cutFramesPerBeat, p.controls, p.countBeats});
        }
        state_ = State::Saving;
        next_ = 0;
        APP_LOG_INFO("sessions", "SAVE session %d, %zu takes", number_, pending_.size());
        return true;
    }
    return false;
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
    files_.read(folderOf(number) + "/" + kSessionText, kTag, kTextBytes);
    waiting_ = true;
    APP_LOG_INFO("sessions", "LOAD session %d", number);
    return true;
}

void Sessions::frame(std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    for (FileWriter::Result r; files_.popResult(r, kTag);)
        result(r, sent, freeMemory);
    if (state_ == State::Saving && ! waiting_)
        saveNext(sent);
}

// One file a turn: each take, then session.txt, which makes it a session
void Sessions::saveNext(std::uint32_t sent)
{
    const std::string folder = folderOf(number_);
    if (next_ < pending_.size())
    {
        auto& p = pending_[next_];
        const std::string bytes = wavBytes(pool_.frames(p.asset), pool_.length(p.asset), rate_);
        pool_.release(p.asset, sent);
        p.asset = {};
        files_.save(folder + "/" + takeFileName(p.pad), bytes, kTag, next_ == 0);
    }
    else if (next_ == pending_.size())
        files_.save(folder + "/" + kSessionText, sessionText(saved_), kTag);
    else
    {
        numbers_.push_back(number_); // the newest first: GCC 13 misreads an insert at the front as a null dereference
        std::rotate(numbers_.begin(), numbers_.end() - 1, numbers_.end());
        stop(numbered("SAVED ", number_, ""), sent);
        return;
    }
    ++next_;
    waiting_ = true;
}

void Sessions::loadNext()
{
    files_.read(folderOf(number_) + "/" + saved_[next_].file, kTag, kTakeBytes);
    waiting_ = true;
}

void Sessions::result(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory)
{
    if (r.path == folder_) // the list
    {
        numbers_.clear();
        for (std::size_t at = 0; at < r.data.size();)
        {
            const auto end = std::min(r.data.find('\n', at), r.data.size());
            if (const int n = sessionNumber(std::string_view(r.data).substr(at, end - at)); n > 0)
                numbers_.push_back(n);
            at = end + 1;
        }
        std::sort(numbers_.begin(), numbers_.end(), std::greater<>());
        listed_ = r.ok;
        listFailed_ = ! r.ok;
        if (! r.ok)
            APP_LOG_WARN("sessions", "SESSIONS not listed: %s", r.error.c_str());
        return;
    }
    if (! waiting_)
        return;
    waiting_ = false;
    if (state_ == State::Saving)
    {
        if (! r.ok)
        {
            APP_LOG_WARN("sessions", "SAVE %s failed: %s", r.path.c_str(), r.error.c_str());
            stop(numbered("", number_, " NOT SAVED"), sent);
        }
        return;
    }
    if (state_ != State::Loading)
        return;
    if (! r.ok)
    {
        APP_LOG_WARN("sessions", "LOAD %s failed: %s", r.path.c_str(), r.error.c_str());
        stop(numbered("", number_, " COULD NOT BE READ"), sent);
        return;
    }
    if (! loaded_) // session.txt
    {
        auto s = parseSession(r.data);
        if (s.format > kSessionFormat)
            stop(numbered("", number_, " IS FROM A NEWER REPHRASE"), sent);
        else if (s.format == 0)
            stop(numbered("", number_, " COULD NOT BE READ"), sent);
        else if (s.pads.empty())
            stop(numbered("", number_, " HAS NO TAKES"), sent);
        else
        {
            saved_ = std::move(s.pads);
            loaded_.emplace();
            loadNext();
        }
        return;
    }
    const auto& pad = saved_[next_];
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
    (*loaded_)[static_cast<std::size_t>(pad.pad)] = {
        h, 0, pad.cutBeats, pad.cutFramesPerBeat, pad.controls, pad.countBeats, pad.name, pad.source};
    if (++next_ < saved_.size())
        loadNext();
    else
    {
        state_ = State::Idle; // loaded_ waits for Home
        saved_.clear();
        frames_ = {};
        APP_LOG_INFO("sessions", "LOAD session %d read", number_);
    }
}

void Sessions::dropLoaded(std::uint32_t sent)
{
    if (! loaded_)
        return;
    for (const auto& p : *loaded_)
        if (! p.empty())
            pool_.release(p.asset, sent);
    loaded_.reset();
}

void Sessions::stop(std::string note, std::uint32_t sent)
{
    for (const auto& p : pending_)
        if (p.asset.valid())
            pool_.release(p.asset, sent);
    pending_.clear();
    saved_.clear();
    dropLoaded(sent);
    frames_ = {};
    state_ = State::Idle;
    waiting_ = false;
    next_ = 0;
    if (! note.empty())
    {
        APP_LOG_INFO("sessions", "%s", note.c_str());
        note_ = std::move(note);
    }
}
} // namespace app
