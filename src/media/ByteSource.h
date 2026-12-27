// The bytes of a track file, wherever it is: read in blocks as they are asked for, since a file on a player's stick
// comes over the network and a take needs a small part of it.
#pragma once

#include "base/Result.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace media
{
class ByteSource
{
public:
    // Reads `count` bytes at `at`, all of them inside the file
    using Fetch = std::function<base::Result<std::vector<std::uint8_t>>(std::uint64_t at, std::size_t count)>;

    static constexpr std::size_t kBlock = std::size_t{64} << 10;
    // The most kept. A file larger than this is read again where it is asked for again.
    static constexpr std::size_t kMostKept = std::size_t{12} << 20;

    ByteSource(std::uint64_t size, Fetch fetch) : size_(size), fetch_(std::move(fetch)) {}

    std::uint64_t size() const noexcept { return size_; }
    std::uint64_t fetched() const noexcept { return fetched_; } // bytes, for the log
    // Why the last read failed, empty when it did not
    const std::string& error() const noexcept { return error_; }

    // Fills `out` from the byte `at`. False when a part of it is outside the file or does not come.
    bool read(std::uint64_t at, std::span<std::uint8_t> out)
    {
        if (at > size_ || out.size() > size_ - at)
            return false;
        if (! out.empty() && ! hold(at, at + out.size()))
            return false;
        for (std::size_t done = 0; done < out.size();)
        {
            const std::uint64_t block = (at + done) / kBlock;
            const auto from = static_cast<std::size_t>((at + done) % kBlock);
            const auto& data = blocks_.at(block);
            const std::size_t n = std::min(out.size() - done, data.size() - from);
            std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), n,
                        out.begin() + static_cast<std::ptrdiff_t>(done));
            done += n;
        }
        return true;
    }

private:
    // The blocks from `from` up to `to`, those missing side by side read in one go
    bool hold(std::uint64_t from, std::uint64_t to)
    {
        const std::uint64_t first = from / kBlock, end = (to + kBlock - 1) / kBlock;
        if ((blocks_.size() + end - first) * kBlock > kMostKept)
            blocks_.clear();
        for (std::uint64_t b = first; b < end;)
        {
            if (blocks_.count(b) != 0)
            {
                ++b;
                continue;
            }
            std::uint64_t last = b + 1;
            while (last < end && blocks_.count(last) == 0)
                ++last;
            const std::uint64_t at = b * kBlock, stop = std::min(size_, last * kBlock);
            auto got = fetch_(at, static_cast<std::size_t>(stop - at));
            if (! got || got.value().size() != stop - at)
            {
                error_ = got ? "A read came back short" : got.error().message;
                return false;
            }
            fetched_ += stop - at;
            const auto& data = got.value();
            for (; b < last; ++b)
            {
                const auto start = static_cast<std::ptrdiff_t>(b * kBlock - at);
                const auto stopAt =
                    static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(stop - at, (b + 1) * kBlock - at));
                blocks_[b].assign(data.begin() + start, data.begin() + stopAt);
            }
        }
        return true;
    }

    std::uint64_t size_ = 0, fetched_ = 0;
    Fetch fetch_;
    std::map<std::uint64_t, std::vector<std::uint8_t>> blocks_;
    std::string error_;
};
} // namespace media
