#pragma once

#include <cstddef>
#include <string>

namespace ns {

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

} // namespace ns
