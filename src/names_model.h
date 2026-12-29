#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace ns {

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

// A game title as plain ASCII: curly quotes and dashes become their plain forms, trademark
// signs go, accents fold. "" when a character is left that has no plain form (Japanese, say).
inline std::string plainTitle(const std::string& raw)
{
    static const struct {
        const char* from;
        const char* to;
    } kReplace[] = {
        {"\xE2\x80\x99", "'"}, {"\xE2\x80\x98", "'"}, {"\xE2\x80\x9C", "\""}, {"\xE2\x80\x9D", "\""},
        {"\xE2\x80\x93", "-"}, {"\xE2\x80\x94", "-"}, {"\xE2\x80\xA6", "..."}, {"\xC2\xA0", " "},
        {"\xE2\x84\xA2", ""},  {"\xC2\xAE", ""},     {"\xC2\xA9", ""},
    };
    std::string text = raw;
    for (const auto& rule : kReplace) {
        const std::string from = rule.from, to = rule.to;
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
    }
    text = foldAccents(text);
    for (unsigned char c : text)
        if (c >= 0x80) return std::string();
    const size_t first = text.find_first_not_of(' ');
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
}

// The PS4 names list (assets/ps4-names.tsv) that the store downloads. A download replaces
// the copy in the data folder only after it passes this check: a size limit, one game per
// line with a name and title IDs, and enough games to be the full list.
inline bool validNamesList(const std::string& text, size_t& games, std::string& error)
{
    constexpr size_t kMaxBytes = 4u * 1024u * 1024u;
    constexpr size_t kMinGames = 10000;
    games = 0;
    if (text.size() > kMaxBytes) {
        error = "The names list is too large.";
        return false;
    }
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0) {
            error = "A line of the names list has no title ID.";
            return false;
        }
        // A title ID is four capitals and five digits (CUSA00001, PPSA01234).
        bool idFound = false;
        size_t from = tab + 1;
        while (from <= line.size() && !idFound) {
            size_t comma = line.find(',', from);
            if (comma == std::string::npos) comma = line.size();
            const std::string id = line.substr(from, comma - from);
            if (id.size() == 9) {
                bool shaped = true;
                for (size_t i = 0; i < 9 && shaped; ++i) {
                    shaped = i < 4 ? (id[i] >= 'A' && id[i] <= 'Z') : (id[i] >= '0' && id[i] <= '9');
                }
                idFound = shaped;
            }
            from = comma + 1;
        }
        if (!idFound) {
            error = "A line of the names list has no valid title ID.";
            return false;
        }
        ++games;
    }
    if (games < kMinGames) {
        error = "The names list is too short.";
        return false;
    }
    return true;
}

// Builds the names list from andshrew/PlayStation-Titles PS4_Titles.tsv (titleId, conceptId,
// name, ...; MIT licence). A concept is one game with all its regions and editions, so its
// title IDs are listed together on one line, under the game's most used plain name.
// Games with no plain name are left out. The result is checked with validNamesList.
inline bool namesListFromTitleData(const std::string& titles, std::string& out, size_t& games, std::string& error)
{
    struct Game {
        std::map<std::string, size_t> names;
        std::vector<std::string> ids;
    };
    std::map<std::string, Game> concepts;
    size_t start = 0;
    while (start < titles.size()) {
        size_t end = titles.find('\n', start);
        if (end == std::string::npos) end = titles.size();
        std::string line = titles.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        std::vector<std::string> fields;
        size_t from = 0;
        while (true) {
            size_t tab = line.find('\t', from);
            if (tab == std::string::npos) {
                fields.push_back(line.substr(from));
                break;
            }
            fields.push_back(line.substr(from, tab - from));
            from = tab + 1;
        }
        if (fields.size() < 3 || fields[0] == "titleId") continue;

        // The title ID without its patch suffix: CUSA00001_00 is CUSA00001.
        const std::string id = fields[0].substr(0, fields[0].find('_'));
        if (id.size() != 9) continue;
        const std::string conceptId = fields[1].empty() ? id : fields[1];
        Game& game = concepts[conceptId];
        bool known = false;
        for (const auto& have : game.ids) known = known || have == id;
        if (!known) game.ids.push_back(id);
        const std::string name = plainTitle(fields[2]);
        if (!name.empty() && name.find_first_of("\t\r\n") == std::string::npos) ++game.names[name];
    }

    out = "# PS4 games: the name (ASCII, accents folded), then the game's title IDs (comma separated).\n"
          "# Source: andshrew/PlayStation-Titles, PS4_Titles.tsv (MIT licence: PS4-NAMES-LICENSE.txt).\n";
    for (const auto& entry : concepts) {
        const Game& game = entry.second;
        std::string best;
        size_t bestCount = 0;
        for (const auto& name : game.names) {
            if (name.second > bestCount) {
                best = name.first;
                bestCount = name.second;
            }
        }
        if (best.empty()) continue;
        out += best + "\t";
        for (size_t i = 0; i < game.ids.size(); ++i) {
            if (i) out += ",";
            out += game.ids[i];
        }
        out += "\n";
    }
    return validNamesList(out, games, error);
}

} // namespace ns
