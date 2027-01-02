// The store's texts: exact rows, filled-in rows, and messages recognised
// after their parts were filled in by the engine.
#include "../src/ui/I18n.h"

#include "../src/torrent.h"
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
    assert(trMessage("Waiting for peers. Will retry automatically.") == "Aguardando peers. Nova tentativa automática.");
    assert(trMessage("3 updated / 0 cached / 0 unavailable") == "3 atualizados / 0 em cache / 0 indisponíveis");
    assert(trMessage("3 updated / 0 cached / 0 unavailable | Saved catalogues retained") ==
           "3 atualizados / 0 em cache / 0 indisponíveis | Catálogos salvos mantidos");
    assert(trMessage("Something new") == "Something new");

    setLanguage(Language::Spanish);
    assert(trMessage("Could not delete downloaded files: USB") == "No se pudieron borrar los archivos (USB).");
    assert(trMessage("Queue could not be saved to disk") == "No se pudo guardar la cola de descargas.");
    setLanguage(Language::Turkish);
    assert(trMessage("TorBox refused the API key. Check it in Settings.") ==
           "TorBox API anahtarını reddetti. Ayarlar'dan kontrol et.");
    setLanguage(Language::French);
    assert(trMessage("Verifying saved pieces: 50%") == "Vérification des parties enregistrées : 50 %");
    assert(trMessage("Installing  73%") == "Installation  73 %");

    // Hungarian: the PC preview code and the console code, and rows with their own Hungarian text.
    assert(languageFromName("hu") == Language::Hungarian && languageFromConsole(24) == Language::Hungarian);
    setLanguage(Language::Hungarian);
    assert(std::string(tr("Close NULL_store")) == "NULL_store bez\xC3\xA1rása");
    assert(std::string(tr("The newest release has no SHA256SUMS.txt.")) == "A legfrissebb kiadásban nincs SHA256SUMS.txt fájl.");
    setLanguage(Language::English);

    for (const auto language : {Language::Portuguese, Language::Spanish, Language::Turkish, Language::French, Language::Italian}) {
        setLanguage(language);
        for (const auto* label : {"BG worker", "Install BG worker", "Start BG worker", "Stop BG worker",
                                  "Checking the download queue…", "BG worker update available",
                                  "Waiting for peers. Will retry automatically.",
                                  "Press L3 to update.", "Saved download history",
                                  "Confirm to stop, update and restart the BG worker.",
                                  "Could not stop the BG worker. Update cancelled.",
                                  "PS4 declined the BG worker update (0x8099008B). Restart the PS4 and try again.",
                                  "PS4 declined removal (0x8099008B). Restart the PS4 before trying again.",
                                  "The BG worker changed. Check Downloads and try again.",
                                  "To use this download method, open Downloads and press L3 to update the BG worker.",
                                  "Reconnecting… Progress may have changed.", "Download queue unavailable",
                                  "Check the download drive and try again.", "View only",
                                  "Repair and start BG worker", "Update and start BG worker", "Update BG worker",
                                  "Reinstall BG worker", "Uninstall BG worker", "Uninstall BG worker?",
                                  "Test torrent connection", "BG worker started. You can close NULL_store.",
                                  "New installation", "Start a new installation?", "Retry",
                                  "Users reported crashes on PS4 14.02 in earlier versions. Use in-app downloads.",
                                  "Not installed.", "Running.", "BG worker started.",
                                  "BG worker is starting. Try again shortly.", "BG worker removed. Your downloads are saved.",
                                  "Seed", "Stop seeding", "Verify files", "Seeding: 3 peers, 12 MB uploaded", "Waiting to seed",
                                  "Finished seeding. Thank you for sharing.", "Debrid downloads are not seeded.",
                                  "Uploads are off in the torrent client settings.",
                                  "Could not start seeding. Check the network and try again.",
                                  "If this keeps failing, close this window, press R3 and verify the files.",
                                  "Waiting to verify files", "Preparing the file check", "Stopping the file check",
                                  "Files verified. No damage found.", "Files repaired and verified.",
                                  "Damaged files found. Downloading the affected parts again.", TORRENT_SEED_DAMAGED,
                                  "The torrent metadata is missing. Verify the files to restore it.",
                                  "Could not start the file check. Try again.",
                                  "Could not read the downloaded files. Check the download drive and try again.",
                                  "Could not prepare the damaged files for repair. Check the download drive and retry.",
                                  "Not enough memory for this transfer. Lower the active downloads in Settings and retry.",
                                  "To verify files, open Downloads and press L3 to update the BG worker.",
                                  "Download options", "Find and repair damage", "Switch to direct torrent",
                                  "Changing the download method", "The download goes on as a direct torrent.",
                                  "The download goes on through the Debrid service.",
                                  "This download cannot use another method.", "This download is already finished.",
                                  "Could not save the download method. Check storage and retry.",
                                  "Could not move the files for the other download method. Check the download drive and retry.",
                                  "Restored the existing download with the chosen method.",
                                  "Restored the existing download with its saved method and progress.",
                                  "To change the download method, open Downloads and press L3 to update the BG worker."}) {
            const auto translated = trMessage(label);
            assert(!translated.empty() && translated != label);
        }
    }
    setLanguage(Language::Spanish);
    assert(trMessage("System installation needs attention (0x80990019). See installer.log for details.") ==
           "Revisa la instalación en PS4 (0x80990019). Consulta installer.log para más detalles.");
    assert(std::string(tr("Install BG worker")) == "Instalar servicio en segundo plano");
    assert(std::string(tr("Start BG worker")) == "Iniciar servicio en segundo plano");
    assert(std::string(tr("Press L3 to update.")) ==
           "Pulsa L3 para actualizar.");
    assert(std::string(tr("View only")) == "Solo lectura");
    assert(trMessage("Users reported crashes on PS4 14.02 in earlier versions. Use in-app downloads.") ==
           "Se notificaron fallos en PS4 14.02 con versiones anteriores. Descarga desde la app.");

    std::cout << "Translations: rows, filled rows and engine messages passed.\n";
}
