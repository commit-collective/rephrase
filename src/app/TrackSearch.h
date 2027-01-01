// The search of the LIBRARY page: the tracks whose title and artist hold every word that was typed, whatever the case
// and the accents. Plain code, tested on the host (tests/library_tree_test.cpp).
#pragma once

#include "link/Library.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace app
{
// UTF-8 text in lower case, its western accents off
inline std::string plainText(std::string_view text)
{
    // U+00C0 to U+00DF. The lower case ones follow in the same order.
    constexpr std::string_view kLetters = "aaaaaaaceeeeiiiidnooooo ouuuuyts";
    static_assert(kLetters.size() == 32);
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c >= 'A' && c <= 'Z')
            out += static_cast<char>(c - 'A' + 'a');
        else if (c == '\xC3' && i + 1 < text.size())
        {
            const auto next = static_cast<unsigned char>(text[++i]);
            out += next == 0xBF ? 'y' : kLetters[next & 0x1F];
        }
        else
            out += c;
    }
    return out;
}

class TrackSearch
{
public:
    // The tracks to search, as places in this list
    void setTracks(const std::vector<prolink::ListedTrack>& tracks)
    {
        texts_.clear();
        texts_.reserve(tracks.size());
        for (const auto& t : tracks)
            texts_.push_back(plainText(t.title + '\n' + t.artist));
        find();
    }
    void clear()
    {
        text_.clear();
        texts_.clear();
        found_.clear();
    }
    void search(std::string text)
    {
        text_ = std::move(text);
        find();
    }
    const std::string& text() const noexcept { return text_; }
    const std::vector<std::uint32_t>& found() const noexcept { return found_; } // none without a word

private:
    void find()
    {
        found_.clear();
        const std::string typed = plainText(text_);
        std::vector<std::string_view> words;
        for (std::string_view left = typed; ! left.empty();)
        {
            const auto end = left.find(' ');
            if (end != 0)
                words.push_back(left.substr(0, end));
            left.remove_prefix(end == std::string_view::npos ? left.size() : end + 1);
        }
        if (words.empty())
            return;
        for (std::size_t i = 0; i < texts_.size(); ++i)
        {
            bool all = true;
            for (const auto word : words)
                all = all && texts_[i].find(word) != std::string::npos;
            if (all)
                found_.push_back(static_cast<std::uint32_t>(i));
        }
    }

    std::string text_;
    std::vector<std::string> texts_; // of the tracks, as they are compared
    std::vector<std::uint32_t> found_;
};
} // namespace app
