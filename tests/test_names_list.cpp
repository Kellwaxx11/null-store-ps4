#include "../src/names_model.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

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

    std::cout << "names list: ok\n";
    return 0;
}
