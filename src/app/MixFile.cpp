#include "app/MixFile.h"

#include "app/SessionFile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace app
{
namespace
{
constexpr double kBar = 4;
constexpr std::uint32_t kMostFrames = 0xFFFF0000u / kMixFrameBytes; // what a WAV file's sizes can say

void put24(std::string& out, float sample)
{
    constexpr float kFull = 8388607.0f;
    const auto v = static_cast<std::int32_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * kFull));
    out += static_cast<char>(v & 0xFF);
    out += static_cast<char>((v >> 8) & 0xFF);
    out += static_cast<char>((v >> 16) & 0xFF);
}

// The first number above every file there, one that was left unfinished too
std::string nextName(const std::string& names)
{
    int last = 0;
    std::istringstream in(names);
    for (std::string name; std::getline(in, name);)
        last = std::max(last, std::atoi(name.c_str()));
    char text[24];
    std::snprintf(text, sizeof text, "%04d.wav", last + 1);
    return text;
}
} // namespace

MixFile::MixFile(std::string folder, FileWriter& files, std::uint32_t rate)
    : folder_(std::move(folder)), files_(files), rate_(rate)
{
}

MixFile::~MixFile()
{
    (void)cancel();
}

void MixFile::start(double from, double beats)
{
    if (! cancel())
        return;
    state_ = State::Waits;
    from_ = from;
    beats_ = beats;
    placed_ = false;
    done_ = 0;
    frames_ = 0;
    files_.list(folder_, kMixListTag);
    ++listings_;
}

void MixFile::add(const engine::MixBlock& block, double now)
{
    if (! running())
        return;
    if (placed_ && block.first != frame_ && state_ == State::Runs)
    {
        state_ = State::Lost;
        return;
    }
    // The block's beat says where in a bar it is, the one before it or `now` which bar
    const double near = placed_ && block.first == frame_ ? next_ : now;
    const double at = block.beat + kBar * std::round((near - block.beat) / kBar);
    placed_ = true;
    frame_ = block.first + static_cast<std::uint64_t>(block.frames);
    next_ = at + block.frames * block.perFrame;
    if (block.perFrame <= 0)
        return;
    const auto frameOf = [&](double beat)
    { return static_cast<int>(std::lround(std::clamp((beat - at) / block.perFrame, -1.0e6, 1.0e6))); };
    int first = 0;
    if (state_ == State::Waits)
    {
        first = std::max(frameOf(from_), 0);
        if (first >= block.frames)
            return;
        state_ = State::Runs;
    }
    const int end = std::clamp(frameOf(from_ + beats_), first, block.frames);
    for (int i = first; i < end; ++i)
        for (int side = 0; side < 2; ++side)
            put24(waiting_, block.samples[static_cast<std::size_t>(2 * i + side)]);
    frames_ += static_cast<std::uint32_t>(end - first);
    done_ = std::clamp(at + end * block.perFrame - from_, 0.0, beats_);
    if (end < block.frames)
        state_ = State::Whole;
    else if (frames_ > kMostFrames)
        state_ = State::TooLong;
}

bool MixFile::cancel()
{
    if (state_ == State::Closes)
        return false;
    if (begun_)
        files_.removeFiles(folder_, {name_ + kNewSuffix}, kMixTag);
    begun_ = false;
    state_ = State::Off;
    waiting_ = {};
    name_.clear();
    return true;
}

float MixFile::share() const noexcept
{
    if (state_ == State::Off)
        return -1;
    return static_cast<float>(done_ / std::max(beats_, 1.0));
}

std::optional<MixFile::Outcome> MixFile::update()
{
    const auto giveUp = [&](std::string why)
    {
        state_ = State::Lost; // in whatever state it was
        (void)cancel();
        return Outcome{{}, std::move(why)};
    };
    for (FileWriter::Result r; files_.popResult(r, kMixListTag);)
    {
        if (--listings_ > 0 || state_ == State::Off) // an earlier file's
            continue;
        if (! r.ok)
            return giveUp(r.error);
        name_ = nextName(r.data);
    }
    for (FileWriter::Result r; files_.popResult(r, kMixTag);)
    {
        if (state_ == State::Off || name_.empty() || (r.path != path() && r.path != path() + kNewSuffix))
            continue;
        if (! r.ok)
            return giveUp(r.error);
        if (r.path == path() && state_ == State::Closes)
        {
            Outcome whole{name_, {}};
            begun_ = false;
            state_ = State::Off;
            name_.clear();
            return whole;
        }
    }
    if (state_ == State::Lost)
        return giveUp("A PART OF IT WAS LOST");
    if (state_ == State::TooLong)
        return giveUp("IT IS TOO LONG FOR A WAV");
    if (state_ == State::Off || state_ == State::Closes || name_.empty())
        return std::nullopt;
    const bool whole = state_ == State::Whole;
    if (waiting_.size() >= static_cast<std::size_t>(rate_) * kMixFrameBytes || (whole && ! waiting_.empty()))
    {
        // The sizes in the first header are put right at the end
        std::string bytes = begun_ ? std::move(waiting_) : mixHeader(0, rate_) + waiting_;
        waiting_ = {};
        files_.append(path(), std::move(bytes), kMixTag, ! begun_);
        begun_ = true;
    }
    if (whole)
    {
        std::string head = mixHeader(frames_, rate_);
        const std::size_t size = head.size() + static_cast<std::size_t>(frames_) * kMixFrameBytes;
        files_.close(path(), std::move(head), size, kMixTag);
        state_ = State::Closes;
    }
    return std::nullopt;
}
} // namespace app
