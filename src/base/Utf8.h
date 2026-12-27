// Reading UTF-8 text character by character.
#pragma once

#include <cstddef>
#include <string_view>

namespace base
{
// Decodes one UTF-8 code point and advances i; invalid bytes decode as U+FFFD.
inline char32_t nextCodepoint(std::string_view s, std::size_t& i) noexcept
{
    const auto b = static_cast<unsigned char>(s[i++]);
    if (b < 0x80)
        return b;
    int extra = (b >= 0xF0) ? 3 : (b >= 0xE0) ? 2 : (b >= 0xC0) ? 1 : -1;
    if (extra < 0)
        return 0xFFFD;
    char32_t cp = b & (0x3F >> extra);
    while (extra-- > 0)
    {
        if (i >= s.size())
            return 0xFFFD;
        cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    }
    return cp;
}
} // namespace base
