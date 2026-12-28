// Listing descriptions: the length cap keeps UTF-8 intact and every source truncates the same way.
#include "game_details.h"

#include <cassert>
#include <cstdio>
#include <string>

// Every character is complete: lead bytes are followed by the right number of continuation bytes.
static bool validUtf8(const std::string& s)
{
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3
                       : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += n;
    }
    return true;
}

static std::string repeat(const std::string& text, size_t count)
{
    std::string out;
    for (size_t i = 0; i < count; ++i) out += text;
    return out;
}

int main()
{
    // Short text is unchanged; long text is cut to the byte limit.
    assert(truncateUtf8("abc", 2) == "ab");
    assert(truncateUtf8("abc", 3) == "abc");
    assert(truncateUtf8("ab cd", 3) == "ab");  // a trailing space left by the cut is dropped

    // Cyrillic letters take two bytes. An odd limit must not split one of them.
    const std::string ru = repeat("я", 3000);  // 6000 bytes
    for (size_t limit : {3999u, 4000u, 4001u}) {
        const std::string cut = truncateUtf8(ru, limit);
        assert(cut.size() <= limit);
        assert(validUtf8(cut));
        assert(cut.size() >= limit - 1);
    }

    // Built-in sources: the labelled post body is cut and stays valid UTF-8.
    const std::string post = "<html><b>Описание:</b> " + repeat("Игра рассказывает историю. ", 400) +
                             "Дополнительная информация:</b> more</html>";
    const std::string described = detailDescription(post);
    assert(!described.empty());
    assert(described.size() <= kMaxDescriptionBytes);
    assert(described.size() > kMaxDescriptionBytes - 4);
    assert(validUtf8(described));
    assert(described.compare(0, std::string("Игра").size(), "Игра") == 0);

    // Metadata fallback: a long description is cut, not dropped.
    const std::string meta = "<html><head><meta name=\"description\" content=\"" +
                             repeat("The story continues. ", 300) + "\"></head></html>";
    const std::string fromMeta = detailDescription(meta);
    assert(!fromMeta.empty());
    assert(fromMeta.size() <= kMaxDescriptionBytes);
    assert(fromMeta.compare(0, 19, "The story continues") == 0);

    // Short metadata is used as it is.
    assert(detailDescription("<meta name=\"description\" content=\"Short.\">") == "Short.");

    std::puts("Game descriptions: UTF-8 cut, built-in and metadata truncation passed.");
    return 0;
}
