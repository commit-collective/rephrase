#include "app/DeckMatch.h"

#include "link/Analysis.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace app
{
namespace
{
constexpr int kDecks = 4, kBands = 3;
constexpr std::int64_t kColumns = 5; // columns to a point: 33 ms, more than the decks' clocks are off by
constexpr double kSilence = 12;      // LINE IN's loudest level, of 255, below which nothing is heard
constexpr double kLeastShare = 0.4;  // of LINE IN's power that a deck has to make up
constexpr double kLead = 1.3;        // how much more another deck has to make up to take over
constexpr int kLooks = 3;            // and for how many looks in a row

using Point = std::array<double, kBands>;
Point power(const base::WaveColumn& c)
{
    const auto square = [](std::uint8_t v) { return static_cast<double>(v) * v; };
    return {square(c.low), square(c.mid), square(c.high)};
}

// The loudest of a track's columns from `fromMs` up to `toMs`
base::WaveColumn trackColumn(const prolink::TrackWave& wave, double fromMs, double toMs)
{
    base::WaveColumn c;
    const auto at = [&wave](double ms) { return static_cast<std::int64_t>(std::floor(ms * wave.perSecond / 1000)); };
    const auto size = static_cast<std::int64_t>(wave.columns.size());
    const auto first = std::max<std::int64_t>(at(fromMs), 0);
    const auto last = std::min(std::max(at(toMs), at(fromMs) + 1), size);
    for (auto i = first; i < last; ++i)
        c.add(wave.columns[static_cast<std::size_t>(i)]);
    return c;
}
} // namespace

std::array<double, 4> DeckMatch::shares(const WaveHistory& lineIn, const std::array<DeckClock, 4>& decks)
{
    std::array<double, 4> out{};
    constexpr double kPointMs = kColumns * WaveHistory::kColumnMs;
    constexpr int kPoints = static_cast<int>(kSpanMs / kPointMs);
    if (lineIn.count() < kPoints * kColumns)
        return out;
    std::vector<Point> heard(static_cast<std::size_t>(kPoints));
    double loudest = 0;
    for (int i = 0; i < kPoints; ++i)
    {
        const auto to = lineIn.count() - static_cast<std::int64_t>(i) * kColumns;
        const auto c = lineIn.loudest(to - kColumns, to);
        loudest = std::max(loudest, static_cast<double>(c.level));
        heard[static_cast<std::size_t>(i)] = power(c);
    }
    if (loudest < kSilence)
        return out;
    std::array<std::vector<Point>, kDecks> played;
    for (std::size_t d = 0; d < played.size(); ++d)
    {
        const auto& deck = decks[d];
        if (! deck.playing || deck.wave == nullptr || ! deck.wave->detailed || deck.positionMs < 0)
            continue;
        played[d].resize(heard.size());
        for (int i = 0; i < kPoints; ++i)
        {
            const double toMs = deck.positionMs - i * kPointMs * deck.rate;
            played[d][static_cast<std::size_t>(i)] = power(trackColumn(*deck.wave, toMs - kPointMs * deck.rate, toMs));
        }
    }
    // LINE IN's power as a sum of the decks', each at a level of its own in each band as a mixer's EQ sets it: the
    // least squares fit with no level below 0, found one deck at a time
    double total = 0;
    std::array<double, kDecks> made{};
    for (std::size_t band = 0; band < kBands; ++band)
    {
        std::array<double, kDecks> level{};
        for (int round = 0; round < 40; ++round)
            for (std::size_t d = 0; d < played.size(); ++d)
            {
                if (played[d].empty())
                    continue;
                double with = 0, own = 0;
                for (std::size_t i = 0; i < heard.size(); ++i)
                {
                    double rest = heard[i][band];
                    for (std::size_t o = 0; o < played.size(); ++o)
                        if (o != d && ! played[o].empty())
                            rest -= level[o] * played[o][i][band];
                    with += rest * played[d][i][band];
                    own += played[d][i][band] * played[d][i][band];
                }
                level[d] = own > 0 ? std::max(0.0, with / own) : 0;
            }
        // What the fit leaves over counts against every deck: a source that is no deck fits none
        double sum = 0, off = 0;
        std::array<double, kDecks> part{};
        for (std::size_t i = 0; i < heard.size(); ++i)
        {
            double fit = 0;
            for (std::size_t d = 0; d < played.size(); ++d)
                if (! played[d].empty())
                {
                    part[d] += level[d] * played[d][i][band];
                    fit += level[d] * played[d][i][band];
                }
            sum += heard[i][band];
            off += std::abs(heard[i][band] - fit);
        }
        total += sum;
        const double good = sum > 0 ? std::max(0.0, 1 - off / sum) : 0;
        for (std::size_t d = 0; d < part.size(); ++d)
            made[d] += part[d] * good;
    }
    if (total > 0)
        for (std::size_t d = 0; d < out.size(); ++d)
            out[d] = made[d] / total;
    return out;
}

void DeckMatch::look(double nowMs, const WaveHistory& lineIn, const std::array<DeckClock, 4>& decks)
{
    if (lookedMs_ >= 0 && nowMs - lookedMs_ < kEveryMs)
        return;
    lookedMs_ = nowMs;
    const auto share = shares(lineIn, decks);
    const auto best = static_cast<std::size_t>(std::max_element(share.begin(), share.end()) - share.begin());
    int lead = share[best] >= kLeastShare ? static_cast<int>(best) + 1 : 0;
    if (deck_ != 0 && lead != 0 && lead != deck_ && share[best] < kLead * share[static_cast<std::size_t>(deck_) - 1])
        lead = deck_; // too close to tell
    if (lead == deck_)
    {
        times_ = 0;
        return;
    }
    times_ = lead == next_ ? times_ + 1 : 1;
    next_ = lead;
    if (times_ >= kLooks)
    {
        deck_ = lead;
        times_ = 0;
    }
}
} // namespace app
