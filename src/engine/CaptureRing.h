// LINE IN's last seconds, kept by the audio thread whatever happens, so a take is cut from it rather than recorded
// into place. A frame is named by its number since the start (64 bits never wrap), and the ring says whether it still
// holds a span of them. A take armed ahead copies its frames as they arrive. A take of what already played (the last
// N beats) copies frames the ring has held for a while, the same way. A second ring keeps what Rephrase plays itself,
// its MAIN or one take, numbered from a later frame so that it lines up with LINE IN's beats.
//
// Plain code: the storage is handed in, so the audio thread never allocates. Interleaved left and right.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace engine
{
class CaptureRing
{
public:
    // `storage` holds 2 * frames floats. The first frame written is numbered `first`. [message] before the audio
    // starts.
    void attach(float* storage, std::size_t frames, std::uint64_t first = 0) noexcept
    {
        data_ = storage;
        capacity_ = frames;
        start_ = written_ = first;
    }

    // What it holds from now on is all there is: the frames before were another source's.
    void forget() noexcept { start_ = written_; }

    std::size_t capacity() const noexcept { return capacity_; }
    std::uint64_t written() const noexcept { return written_; } // the number of the next frame to come
    std::uint64_t oldest() const noexcept { return std::max(start_, written_ > capacity_ ? written_ - capacity_ : 0); }
    // Whether frames [from, to) are all still in the ring.
    bool holds(std::uint64_t from, std::uint64_t to) const noexcept
    {
        return capacity_ != 0 && from <= to && from >= oldest() && to <= written_;
    }

    // Appends n frames. A null side is silence.
    void write(const float* left, const float* right, std::size_t n) noexcept
    {
        if (capacity_ == 0)
            return;
        for (std::size_t i = 0; i < n;)
        {
            const std::size_t at = static_cast<std::size_t>(written_ % capacity_);
            const std::size_t run = std::min(n - i, capacity_ - at);
            float* out = data_ + 2 * at;
            for (std::size_t k = 0; k < run; ++k)
            {
                out[2 * k] = left != nullptr ? left[i + k] : 0.0f;
                out[2 * k + 1] = right != nullptr ? right[i + k] : 0.0f;
            }
            i += run;
            written_ += run;
        }
    }

    // Copies frames [from, from + n) to `out`, interleaved. holds(from, from + n) must be true.
    void read(std::uint64_t from, std::size_t n, float* out) const noexcept
    {
        for (std::size_t i = 0; i < n;)
        {
            const std::size_t at = static_cast<std::size_t>((from + i) % capacity_);
            const std::size_t run = std::min(n - i, capacity_ - at);
            std::copy(data_ + 2 * at, data_ + 2 * (at + run), out + 2 * i);
            i += run;
        }
    }

private:
    float* data_ = nullptr;
    std::size_t capacity_ = 0;
    std::uint64_t start_ = 0, written_ = 0;
};
} // namespace engine
