#include "../src/names_model.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

using ns::namesListFromTitleData;
using ns::plainTitle;
using ns::validNamesList;

static std::string listOf(size_t games, const std::string& idPattern = "CUSA%05zu") {
    std::string text = "# header\n";
    char id[32];
    for (size_t i = 0; i < games; ++i) {
        snprintf(id, sizeof id, idPattern.c_str(), i + 1);
        text += "GAME " + std::to_string(i) + "\t" + id + "\n";
    }
    return text;
}

int main() {
    size_t games = 0;
    std::string error;

    // A list of the right shape with enough games passes and counts its games.
    assert(validNamesList(listOf(10000), games, error) && games == 10000);
    // Windows line ends are accepted.
    std::string crlf = listOf(10000);
    for (size_t p = 0; (p = crlf.find('\n', p)) != std::string::npos; p += 2) crlf.insert(p, "\r");
    assert(validNamesList(crlf, games, error) && games == 10000);
    // Several IDs on one line: one valid ID is enough.
    assert(validNamesList(listOf(9999) + "ODD\tCUSA1,PPSA01234\n", games, error) && games == 10000);

    // Too few games is not the full list.
    assert(!validNamesList(listOf(500), games, error) && error == "The names list is too short.");
    // A line with no title ID is refused.
    assert(!validNamesList(listOf(10000) + "NO ID HERE\n", games, error));
    assert(!validNamesList(listOf(10000) + "NAME ONLY\t\n", games, error));
    // An ID that is not four capitals and five digits is refused.
    assert(!validNamesList(listOf(10000) + "BAD\tCUSA123456\n", games, error));
    assert(!validNamesList(listOf(10000) + "BAD\tcusa00001\n", games, error));
    // Empty input and HTML error pages are refused.
    assert(!validNamesList("", games, error));
    assert(!validNamesList("<html><body>Not found</body></html>\n", games, error));
    // Over the size limit is refused.
    assert(!validNamesList(std::string(4u * 1024u * 1024u + 1, '#'), games, error) && error == "The names list is too large.");

    // The bundled list (what the store ships) passes the same check.
    std::ifstream file("assets/ps4-names.tsv", std::ios::binary);
    assert(file);
    std::stringstream buffer;
    buffer << file.rdbuf();
    assert(validNamesList(buffer.str(), games, error));
    assert(games >= 16000);

    // Plain names: trademark signs go, curly quotes and dashes plain, accents folded.
    assert(plainTitle("KILLZONE\xE2\x84\xA2 SHADOW FALL") == "KILLZONE SHADOW FALL");
    assert(plainTitle("Assassin\xE2\x80\x99s Creed \xE2\x80\x93 Black Flag") == "Assassin's Creed - Black Flag");
    assert(plainTitle("Ragnar\xC3\xB6k") == "Ragnarok");
    assert(plainTitle("\xE3\x83\x9D\xE3\x82\xB1\xE3\x83\xA2\xE3\x83\xB3").empty());
    assert(plainTitle("   ").empty());

    // andshrew's title data: one line per game (concept), its plain name, then every ID of the game.
    std::string titles = "titleId\tconceptId\tname\tcontentId\n";
    titles += "CUSA00001_00\t10000974\tTHE PLAYROOM\tIP9100\n";
    titles += "CUSA00550_00\t10000974\tTHE PLAYROOM\tIP9100\n";
    titles += "CUSA00002_00\t202335\tKILLZONE\xE2\x84\xA2 SHADOW FALL\tEP9000\n";
    titles += "CUSA00002_01\t202335\tKILLZONE SHADOW FALL\tEP9000\n";
    titles += "CUSA00003_00\t1\t\xE3\x83\x9D\xE3\x82\xB1\xE3\x83\xA2\xE3\x83\xB3\tX\n";
    char row[160];
    for (size_t i = 0; i < 10000; ++i) {
        snprintf(row, sizeof row, "PPSA%05zu_00\t%zu\tGame %zu\tX\n", i + 1, 500000 + i, i);
        titles += row;
    }
    std::string list;
    assert(namesListFromTitleData(titles, list, games, error) && games == 10002); // 10000 generated games, THE PLAYROOM, KILLZONE
    assert(list.find("THE PLAYROOM\tCUSA00001,CUSA00550\n") != std::string::npos);
    assert(list.find("KILLZONE SHADOW FALL\tCUSA00002\n") != std::string::npos);
    assert(list.find("Game 7\tPPSA00008\n") != std::string::npos);
    // A game with no plain name is left out; the list is checked again.
    assert(list.find("CUSA00003") == std::string::npos);
    assert(validNamesList(list, games, error));
    // Too little title data is refused.
    assert(!namesListFromTitleData("titleId\tconceptId\tname\n", list, games, error));

    std::cout << "names list: ok\n";
    return 0;
}
