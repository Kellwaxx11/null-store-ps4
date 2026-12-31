// The store's texts: exact rows, filled-in rows, and messages recognised
// after their parts were filled in by the engine.
#include "../src/ui/I18n.h"

#include <cassert>
#include <iostream>
#include <string>

using namespace ns;

int main()
{
    assert(languageFromConsole(17) == Language::Portuguese && languageFromConsole(19) == Language::Turkish &&
           languageFromConsole(1) == Language::English && languageFromConsole(20) == Language::Spanish);

    setLanguage(Language::English);
    assert(std::string(tr("Settings")) == "Settings");
    assert(trf("{0} versions", "3") == "3 versions");
    assert(trMessage("Downloading from TorBox (1/2): game.pkg") == "Downloading from TorBox (1/2): game.pkg");

    setLanguage(Language::Portuguese);
    assert(std::string(tr("Settings")) == "Configurações");
    assert(std::string(tr("Unknown text")) == "Unknown text");
    assert(trf("{0} versions", "3") == "3 versões");
    assert(trf("SEARCH: \"{0}\"", "GOD") == "BUSCA: \"GOD\"");
    assert(trMessage("Added to Downloads.") == "Adicionado aos downloads.");
    assert(trMessage("Downloading from TorBox (1/2): game.pkg") == "Baixando do TorBox (1/2): game.pkg");
    assert(trMessage("TorBox is downloading the torrent: 45% (downloading)") ==
           "TorBox está baixando o torrent: 45% (downloading)");
    assert(trMessage("Connecting to peers: 3 connected, 40 known") == "Conectando a peers: 3 conectados, 40 conhecidos");
    assert(trMessage("3 updated / 0 cached / 0 unavailable") == "3 atualizados / 0 em cache / 0 indisponíveis");
    assert(trMessage("3 updated / 0 cached / 0 unavailable | Saved catalogues retained") ==
           "3 atualizados / 0 em cache / 0 indisponíveis | Catálogos salvos mantidos");
    assert(trMessage("Something new") == "Something new");
    // Install update dialog: each text is filled in, in the chosen language.
    assert(trf("The update is saved at {0}. Close NULL_store, then install it with Settings > Debug Settings > Game > Package Installer.",
               "/data/pkg/NULL_store-update.pkg") ==
           "A atualização foi salva em /data/pkg/NULL_store-update.pkg. Feche o NULL_store e instale-a com Settings > Debug Settings > Game > Package Installer.");

    setLanguage(Language::Turkish);
    assert(trMessage("TorBox refused the API key. Check it in Settings.") ==
           "TorBox API anahtarını reddetti. Ayarlar'dan kontrol et.");
    setLanguage(Language::French);
    assert(trMessage("Verifying saved pieces: 50%") == "Vérification des parties enregistrées : 50 %");

    assert(languageFromConsole(24) == Language::Hungarian && languageFromName("hu") == Language::Hungarian);
    setLanguage(Language::Hungarian);
    assert(std::string(tr("Settings")) == "Beállítások");
    assert(trf("SEARCH: \"{0}\"", "GOD") == "KERESÉS: \"GOD\"");
    assert(trMessage("Connecting to peers: 3 connected, 40 known") == "Csatlakozás a peerekhez: 3 csatlakozott, 40 ismert");
    assert(trMessage("3 updated / 0 cached / 0 unavailable | Saved catalogues retained") ==
           "3 frissítve / 0 gyorsítótárból / 0 nem érhető el | A mentett katalógusok megmaradtak");
    assert(trMessage("Downloading from TorBox (1/2): game.pkg") == "Letöltés innen: TorBox (1/2): game.pkg");

    assert(trMessage("Up to date  \xC2\xB7  build 38") == "Naprakész  \xC2\xB7  38. build");
    assert(trMessage("Downloading build 39  \xC2\xB7  42%") == "39. build letöltése  \xC2\xB7  42%");
    assert(trMessage("NULL_store build 39 is available. Open Settings to install it.") ==
           "Elérhető a NULL_store 39. buildje. A telepítéshez nyisd meg a Beállításokat.");
    assert(trMessage("Build 39 saved  \xC2\xB7  install it with Package Installer") ==
           "39. build mentve  \xC2\xB7  telepítsd a Package Installerrel");
    assert(std::string(tr("Language")) == "Nyelv" && std::string(tr("Checking\xE2\x80\xA6")) == "Ellenőrzés\xE2\x80\xA6");
    assert(std::string(tr("Open PS4 Settings")) == "PS4 beállításainak megnyitása");
    assert(trf("Could not open Settings ({0}). Open it yourself: Settings > Debug Settings > Game > Package Installer.", "0x80020003") ==
           "A beállítások nem nyithatók meg (0x80020003). Nyisd meg kézzel: Settings > Debug Settings > Game > Package Installer.");

    std::cout << "Translations: rows, filled rows and engine messages passed.\n";
}
