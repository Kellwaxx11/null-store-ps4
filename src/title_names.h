#pragma once
// The PS4 games and their title IDs (assets/ps4-names.tsv, from andshrew/PlayStation-Titles,
// MIT licence). A game has a title ID for each region and edition, so every ID of one game
// maps to one canonical ID, and cards that carry different IDs of the same game merge.
// A card with no ID takes the ID of the game its name names, but only when that name
// names exactly one game.
#include "catalog.h"
#include "ui/GameText.h"

#include <map>
#include <string>
#include <vector>

// The Latin letters with accents (UTF-8 U+00C0..U+00FF) as their plain letters, so that
// "Ragnarök" and "Ragnarok" name the same game. '-' marks a sign that is not a letter.
inline std::string foldAccents(const std::string& text)
{
    static const char* const plain = "AAAAAAACEEEEIIIIDNOOOOO-OUUUUYTsaaaaaaaceeeeiiiidnooooo-ouuuuyty";
    std::string out;
    for (size_t i = 0; i < text.size();) {
        if (static_cast<unsigned char>(text[i]) == 0xC3 && i + 1 < text.size()) {
            const int index = static_cast<unsigned char>(text[i + 1]) - 0x80;
            if (index >= 0 && index < 64) {
                if (plain[index] != '-') out += plain[index];
                i += 2;
                continue;
            }
        }
        out += text[i++];
    }
    return out;
}

// The key that names a game: its letters and digits, with accents folded.
inline std::string nameKeyOf(const std::string& title)
{
    return ns::titleKey(foldAccents(title));
}

struct TitleNames {
    std::map<std::string, std::string> canonical; // title ID -> canonical ID of its game
    std::map<std::string, std::string> byName;    // titleKey(name) -> canonical ID; "" when ambiguous
    bool loaded = false;

    void load(const std::string& path)
    {
        canonical.clear();
        byName.clear();
        const std::string text = readFile(path);
        size_t start = 0;
        while (start < text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(start, end - start);
            start = end + 1;
            const size_t tab = line.find('\t');
            if (line.empty() || line[0] == '#' || tab == std::string::npos) continue;

            std::vector<std::string> ids;
            size_t from = tab + 1;
            while (from <= line.size()) {
                size_t comma = line.find(',', from);
                if (comma == std::string::npos) comma = line.size();
                if (comma > from) ids.push_back(line.substr(from, comma - from));
                from = comma + 1;
            }
            if (ids.empty()) continue;
            std::string first = ids[0];
            for (const auto& id : ids)
                if (id < first) first = id;
            for (const auto& id : ids) canonical[id] = first;

            const std::string key = nameKeyOf(line.substr(0, tab));
            if (key.empty()) continue;
            const auto found = byName.find(key);
            if (found == byName.end()) byName[key] = first;
            else found->second.clear(); // two games with this name: it names none
        }
        loaded = !canonical.empty();
    }

    std::string canonicalId(const std::string& id) const
    {
        const auto found = canonical.find(id);
        return found == canonical.end() ? id : found->second;
    }

    // A name is trusted only when its letters and digits make at least this many characters.
    // Shorter names ("Remake", "Hades") are common words that name other games too often.
    static constexpr size_t kMinNameKey = 10;

    // The ID of the one game this title names, or "" when none or several do.
    std::string idForName(const std::string& title) const
    {
        const std::string key = nameKeyOf(title);
        if (key.size() < kMinNameKey) return std::string();
        const auto found = byName.find(key);
        return found == byName.end() ? std::string() : found->second;
    }
};
