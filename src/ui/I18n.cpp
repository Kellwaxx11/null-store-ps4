#include "ui/I18n.h"

#include <cstring>
#include <unordered_map>
#include <vector>

namespace ns {

namespace {

struct Row {
    const char* en;
    const char* pt; // Brazilian Portuguese
    const char* es;
    const char* tr;
    const char* fr;
    const char* it;
    const char* hu; // Hungarian
};

// clang-format off
const Row kRows[] = {
    // Tabs and collections
    { "All games", "Todos os jogos", "Todos los juegos", "Tüm oyunlar", "Tous les jeux", "Tutti i giochi", "Minden játék" },
    { "Favorites", "Favoritos", "Favoritos", "Favoriler", "Favoris", "Preferiti", "Kedvencek" },
    { "2024 & newer", "2024 em diante", "2024 en adelante", "2024 ve sonrası", "2024 et après", "Dal 2024", "2024 és újabb" },
    { "Downloads", "Downloads", "Descargas", "İndirmeler", "Téléchargements", "Download", "Letöltések" },
    { "ALL GAMES", "TODOS OS JOGOS", "TODOS LOS JUEGOS", "TÜM OYUNLAR", "TOUS LES JEUX", "TUTTI I GIOCHI", "MINDEN JÁTÉK" },
    { "FAVORITES", "FAVORITOS", "FAVORITOS", "FAVORİLER", "FAVORIS", "PREFERITI", "KEDVENCEK" },
    { "2024 & NEWER", "2024 EM DIANTE", "2024 EN ADELANTE", "2024 VE SONRASI", "2024 ET APRÈS", "DAL 2024", "2024 ÉS ÚJABB" },
    { "DOWNLOADS", "DOWNLOADS", "DESCARGAS", "İNDİRMELER", "TÉLÉCHARGEMENTS", "DOWNLOAD", "LETÖLTÉSEK" },
    { "SEARCH: \"{0}\"", "BUSCA: \"{0}\"", "BÚSQUEDA: \"{0}\"", "ARAMA: \"{0}\"", "RECHERCHE : \"{0}\"", "RICERCA: \"{0}\"", "KERESÉS: \"{0}\"" },
    { "{0} game", "{0} jogo", "{0} juego", "{0} oyun", "{0} jeu", "{0} gioco", "{0} játék" },
    { "{0} games", "{0} jogos", "{0} juegos", "{0} oyun", "{0} jeux", "{0} giochi", "{0} játék" },
    { "{0} versions", "{0} versões", "{0} versiones", "{0} sürüm", "{0} versions", "{0} versioni", "{0} verzió" },

    // Catalogue
    { "No games found", "Nenhum jogo encontrado", "No se encontraron juegos", "Oyun bulunamadı", "Aucun jeu trouvé", "Nessun gioco trovato", "Nincs találat" },
    { "Press SQUARE on a game to save it here.", "Pressione QUADRADO em um jogo para salvá-lo aqui.", "Pulsa CUADRADO en un juego para guardarlo aquí.", "Buraya kaydetmek için bir oyunda KARE tuşuna bas.", "Appuyez sur CARRÉ sur un jeu pour l'enregistrer ici.", "Premi QUADRATO su un gioco per salvarlo qui.", "Nyomd meg a NÉGYZETET egy játékon, hogy ide mentsd." },
    { "Press TRIANGLE to change your search, or CIRCLE to reset.", "Pressione TRIÂNGULO para mudar a busca ou CÍRCULO para limpar.", "Pulsa TRIÁNGULO para cambiar la búsqueda o CÍRCULO para restablecerla.", "Aramayı değiştirmek için ÜÇGEN, sıfırlamak için DAİRE tuşuna bas.", "Appuyez sur TRIANGLE pour modifier la recherche, ou ROND pour la réinitialiser.", "Premi TRIANGOLO per cambiare la ricerca o CERCHIO per azzerarla.", "A HÁROMSZÖG módosítja a keresést, a KÖR törli." },
    { "Clear", "Limpar", "Borrar", "Temizle", "Effacer", "Cancella", "Törlés" },
    { "Details", "Detalhes", "Detalles", "Ayrıntılar", "Détails", "Dettagli", "Részletek" },
    { "Search", "Buscar", "Buscar", "Ara", "Rechercher", "Cerca", "Keresés" },
    { "Favorite", "Favoritar", "Favorito", "Favori", "Favori", "Preferito", "Kedvenc" },
    { "Remove favorite", "Remover favorito", "Quitar favorito", "Favorilerden çıkar", "Retirer des favoris", "Rimuovi dai preferiti", "Kedvenc törlése" },
    { "Page", "Página", "Página", "Sayfa", "Page", "Pagina", "Oldal" },
    { "Settings", "Configurações", "Ajustes", "Ayarlar", "Paramètres", "Impostazioni", "Beállítások" },

    // Game page
    { "GAME DETAILS", "DETALHES DO JOGO", "DETALLES DEL JUEGO", "OYUN AYRINTILARI", "DÉTAILS DU JEU", "DETTAGLI DEL GIOCO", "JÁTÉK ADATAI" },
    { "Download", "Baixar", "Descargar", "İndir", "Télécharger", "Scarica", "Letöltés" },
    { "Go to downloads", "Ir para downloads", "Ir a descargas", "İndirmelere git", "Voir les téléchargements", "Vai ai download", "Ugrás a letöltésekhez" },
    { "Screenshots", "Capturas de tela", "Capturas de pantalla", "Ekran görüntüleri", "Captures d’écran", "Screenshot", "Képernyőképek" },
    { "Trailer / preview", "Trailer / prévia", "Tráiler / avance", "Fragman / önizleme", "Bande-annonce / aperçu", "Trailer / anteprima", "Előzetes / előnézet" },
    { "Change version", "Alterar versão", "Cambiar versión", "Sürümü değiştir", "Changer de version", "Cambia versione", "Verzió váltása" },
    { "Select version", "Selecionar versão", "Elegir versión", "Sürüm seç", "Choisir la version", "Seleziona versione", "Verzió kiválasztása" },
    { "View screenshot", "Ver captura", "Ver captura", "Ekran görüntüsünü aç", "Voir la capture", "Mostra screenshot", "Képernyőkép megnyitása" },
    { "Left / Right", "Esquerda / Direita", "Izquierda / Derecha", "Sol / Sağ", "Gauche / Droite", "Sinistra / Destra", "Balra / Jobbra" },
    { "Play trailer", "Reproduzir trailer", "Ver tráiler", "Fragmanı oynat", "Lire la bande-annonce", "Riproduci trailer", "Előzetes lejátszása" },
    { "Loading media…", "Carregando mídia…", "Cargando contenido multimedia…", "Medya yükleniyor…", "Chargement des médias…", "Caricamento contenuti…", "Média betöltése…" },
    { "Refreshing catalogue…", "Atualizando catálogo…", "Actualizando catálogo…", "Katalog yenileniyor…", "Actualisation du catalogue…", "Aggiornamento catalogo…", "Katalógus frissítése…" },
    { "Preparing playback…", "Preparando reprodução…", "Preparando reproducción…", "Oynatma hazırlanıyor…", "Préparation de la lecture…", "Preparazione riproduzione…", "Lejátszás előkészítése…" },
    { "Buffering trailer…", "Carregando trailer…", "Cargando el tráiler…", "Fragman yükleniyor…", "Mise en mémoire tampon…", "Caricamento trailer…", "Előzetes pufferelése…" },
    { "This source requires a full download.", "Esta fonte exige o download completo.", "Esta fuente requiere la descarga completa.", "Bu kaynak tam indirme gerektiriyor.", "Cette source demande un téléchargement complet.", "Questa fonte richiede il download completo.", "Ez a forrás teljes letöltést igényel." },
    { "The trailer link is no longer available.", "O link do trailer não está mais disponível.", "El enlace del tráiler ya no está disponible.", "Fragman bağlantısı artık kullanılamıyor.", "Le lien de la bande-annonce est indisponible.", "Il link del trailer non è più disponibile.", "Az előzetes linkje már nem érhető el." },
    { "The PS4 could not load the trailer link.", "O PS4 não conseguiu abrir o link do trailer.", "La PS4 no pudo abrir el enlace del tráiler.", "PS4 fragman bağlantısını açamadı.", "La PS4 n’a pas pu ouvrir le lien de la bande-annonce.", "La PS4 non ha potuto aprire il link del trailer.", "A PS4 nem tudta betölteni az előzetes linkjét." },
    { "This trailer is unsupported on this PS4.", "Este trailer é incompatível com este PS4.", "Este tráiler es incompatible con esta PS4.", "Bu fragman bu PS4’te desteklenmiyor.", "Cette PS4 ne prend pas en charge cette bande-annonce.", "Questa PS4 non supporta questo trailer.", "Ezt az előzetest ez a PS4 nem támogatja." },
    { "This trailer could not play on this PS4.", "Não foi possível reproduzir este trailer no PS4.", "No se pudo reproducir este tráiler en la PS4.", "Fragman bu PS4’te oynatılamadı.", "La lecture de cette bande-annonce a échoué sur la PS4.", "Impossibile riprodurre questo trailer sulla PS4.", "Ezt az előzetest ez a PS4 nem tudta lejátszani." },
    { "Trailer finished", "Trailer concluído", "Tráiler terminado", "Fragman bitti", "Bande-annonce terminée", "Trailer terminato", "Az előzetes véget ért" },
    { "Open this link on your phone", "Abra este link no celular", "Abre este enlace en tu móvil", "Bağlantıyı telefonda aç", "Ouvrir ce lien sur votre téléphone", "Apri questo link sul telefono", "Nyisd meg ezt a linket a telefonodon" },
    { "Download this version", "Baixar esta versão", "Descargar esta versión", "Bu sürümü indir", "Télécharger cette version", "Scarica questa versione", "Verzió letöltése" },
    { "Back", "Voltar", "Atrás", "Geri", "Retour", "Indietro", "Vissza" },
    { "VERSIONS", "VERSÕES", "VERSIONES", "SÜRÜMLER", "VERSIONS", "VERSIONI", "VERZIÓK" },
    { "Version not given", "Versão não informada", "Versión no indicada", "Sürüm belirtilmemiş", "Version non indiquée", "Versione non indicata", "Nincs megadva verzió" },
    { "Size on page", "Tamanho na página", "Tamaño en la página", "Boyut sayfada", "Taille sur la page", "Dimensione nella pagina", "Méret az oldalon" },

    // Starting a download
    { "Checking torrent link", "Verificando link torrent", "Verificando enlace torrent", "Torrent bağlantısı kontrol ediliyor", "Vérification du lien torrent", "Verifica del link torrent", "Torrent link ellenőrzése" },
    { "Choose a torrent", "Escolha um torrent", "Elige un torrent", "Bir torrent seç", "Choisissez un torrent", "Scegli un torrent", "Válassz torrentet" },
    { "Add to downloads", "Adicionar aos downloads", "Añadir a descargas", "İndirmelere ekle", "Ajouter aux téléchargements", "Aggiungi ai download", "Hozzáadás a letöltésekhez" },

    // Download queue
    { "TRANSFER QUEUE", "FILA DE TRANSFERÊNCIAS", "COLA DE TRANSFERENCIAS", "AKTARIM KUYRUĞU", "FILE DE TRANSFERTS", "CODA DI TRASFERIMENTO", "LETÖLTÉSI SOR" },
    { "UP TO {0} ACTIVE DOWNLOADS", "ATÉ {0} DOWNLOADS ATIVOS", "HASTA {0} DESCARGAS ACTIVAS", "EN FAZLA {0} ETKİN İNDİRME", "JUSQU'À {0} TÉLÉCHARGEMENTS ACTIFS", "FINO A {0} DOWNLOAD ATTIVI", "LEGFELJEBB {0} AKTÍV LETÖLTÉS" },
    { "UP TO {0} ACTIVE DOWNLOAD", "ATÉ {0} DOWNLOAD ATIVO", "HASTA {0} DESCARGA ACTIVA", "EN FAZLA {0} ETKİN İNDİRME", "JUSQU'À {0} TÉLÉCHARGEMENT ACTIF", "FINO A {0} DOWNLOAD ATTIVO", "LEGFELJEBB {0} AKTÍV LETÖLTÉS" },
    { "UP TO 2 ACTIVE DOWNLOADS", "ATÉ 2 DOWNLOADS ATIVOS", "HASTA 2 DESCARGAS ACTIVAS", "EN FAZLA 2 ETKİN İNDİRME", "JUSQU'À 2 TÉLÉCHARGEMENTS ACTIFS", "FINO A 2 DOWNLOAD ATTIVI", "LEGFELJEBB 2 AKTÍV LETÖLTÉS" },
    { "Checking the download queue…", "Verificando a fila de downloads…", "Comprobando la cola de descargas…", "İndirme kuyruğu kontrol ediliyor…", "Vérification de la file de téléchargements…", "Verifica della coda dei download…", "A letöltési sor ellenőrzése…" },
    { "BG worker update available", "Atualização do serviço disponível", "Actualización del servicio disponible", "Arka plan hizmeti güncellemesi mevcut", "Mise à jour du service disponible", "Aggiornamento del servizio disponibile", "BG worker-frissítés érhető el" },
    { "Press L3 to update.", "Pressione L3 para atualizar.", "Pulsa L3 para actualizar.", "Güncellemek için L3'e bas.", "Appuyez sur L3 pour mettre à jour.", "Premi L3 per aggiornare.", "Frissítéshez nyomja meg az L3 gombot." },
    { "Confirm to stop, update and restart the BG worker.", "Confirme para parar, atualizar e reiniciar o serviço.", "Confirma para detener, actualizar y reiniciar el servicio.", "Hizmeti durdurmak, güncellemek ve yeniden başlatmak için onayla.", "Confirmez pour arrêter, mettre à jour et redémarrer le service.", "Conferma per arrestare, aggiornare e riavviare il servizio.", "Erősítse meg a leállítást, a frissítést és a BG worker újraindítását." },
    { "Could not stop the BG worker. Update cancelled.", "Não foi possível parar o serviço. Atualização cancelada.", "No se pudo detener el servicio. Actualización cancelada.", "Hizmet durdurulamadı. Güncelleme iptal edildi.", "Impossible d’arrêter le service. Mise à jour annulée.", "Impossibile arrestare il servizio. Aggiornamento annullato.", "A BG workert nem sikerült leállítani. A frissítés megszakítva." },
    { "PS4 declined the BG worker update (0x8099008B). Restart the PS4 and try again.", "O PS4 recusou a atualização do serviço (0x8099008B). Reinicie o PS4 e tente de novo.", "La PS4 rechazó la actualización del servicio (0x8099008B). Reinicia la PS4 e inténtalo de nuevo.", "PS4 hizmet güncellemesini reddetti (0x8099008B). PS4’ü yeniden başlat ve tekrar dene.", "La PS4 a refusé la mise à jour du service (0x8099008B). Redémarrez la PS4 et réessayez.", "La PS4 ha rifiutato l’aggiornamento del servizio (0x8099008B). Riavvia la PS4 e riprova.", "A PS4 elutasította a BG worker frissítését (0x8099008B). Indítsa újra a PS4-et, és próbálja újra." },
    { "PS4 declined removal (0x8099008B). Restart the PS4 before trying again.", "O PS4 recusou a remoção (0x8099008B). Reinicie o PS4 antes de tentar de novo.", "La PS4 rechazó la desinstalación (0x8099008B). Reinicia la PS4 antes de volver a intentarlo.", "PS4 kaldırmayı reddetti (0x8099008B). Tekrar denemeden önce PS4’ü yeniden başlat.", "La PS4 a refusé la désinstallation (0x8099008B). Redémarrez la PS4 avant de réessayer.", "La PS4 ha rifiutato la disinstallazione (0x8099008B). Riavvia la PS4 prima di riprovare.", "A PS4 elutasította az eltávolítást (0x8099008B). Próbálkozás előtt indítsa újra a PS4-et." },
    { "The BG worker changed. Check Downloads and try again.", "O serviço mudou. Confira os Downloads e tente de novo.", "El servicio ha cambiado. Revisa Descargas e inténtalo de nuevo.", "Hizmet değişti. İndirmeleri kontrol et ve tekrar dene.", "Le service a changé. Vérifiez les téléchargements et réessayez.", "Il servizio è cambiato. Controlla i download e riprova.", "A BG worker megváltozott. Ellenőrizze a Letöltéseket, és próbálja újra." },
    { "To use this folder, open Downloads and press L3 to update the BG worker.", "Para usar esta pasta, abra Downloads e pressione L3 para atualizar o serviço.", "Para usar esta carpeta, abre Descargas y pulsa L3 para actualizar el servicio.", "Bu klasörü kullanmak için İndirmeler’i aç ve hizmeti güncellemek için L3’e bas.", "Pour utiliser ce dossier, ouvrez Téléchargements et appuyez sur L3 pour mettre à jour le service.", "Per usare questa cartella, apri Download e premi L3 per aggiornare il servizio.", "A mappa használatához nyissa meg a Letöltéseket, és nyomja meg az L3 gombot a BG worker frissítéséhez." },
    { "To use this download method, open Downloads and press L3 to update the BG worker.", "Para usar este método, abra Downloads e pressione L3 para atualizar o serviço.", "Para usar este método, abre Descargas y pulsa L3 para actualizar el servicio.", "Bu yöntemi kullanmak için İndirmeler’i aç ve hizmeti güncellemek için L3’e bas.", "Pour utiliser cette méthode, ouvrez Téléchargements et appuyez sur L3 pour mettre à jour le service.", "Per usare questo metodo, apri Download e premi L3 per aggiornare il servizio.", "Ezt a letöltési módot a Letöltések megnyitásával és az L3 gombbal, a BG worker frissítése után használhatja." },
    { "Saved download history", "Histórico de downloads salvo", "Historial de descargas guardado", "Kayıtlı indirme geçmişi", "Historique des téléchargements enregistré", "Cronologia dei download salvata", "Mentett letöltési előzmények" },
    { "Reconnecting… Progress may have changed.", "Reconectando… O progresso pode ter mudado.", "Reconectando… El progreso puede haber cambiado.", "Yeniden bağlanılıyor… İlerleme değişmiş olabilir.", "Reconnexion… La progression a pu changer.", "Riconnessione… L’avanzamento potrebbe essere cambiato.", "Újracsatlakozás… Az állapot közben változhatott." },
    { "Download queue unavailable", "Fila de downloads indisponível", "Cola de descargas no disponible", "İndirme kuyruğuna erişilemiyor", "File de téléchargements indisponible", "Coda dei download non disponibile", "A letöltési sor nem érhető el" },
    { "Check the download drive and try again.", "Verifique a unidade de download e tente de novo.", "Comprueba la unidad de descarga e inténtalo de nuevo.", "İndirme sürücüsünü kontrol edip tekrar dene.", "Vérifiez le disque de téléchargement et réessayez.", "Controlla l’unità di download e riprova.", "Ellenőrizze a letöltési meghajtót, és próbálja újra." },
    { "View only", "Somente leitura", "Solo lectura", "Salt okunur", "Lecture seule", "Sola lettura", "Csak megtekintés" },
    { "Your download queue is empty", "Sua fila de downloads está vazia", "Tu cola de descargas está vacía", "İndirme kuyruğun boş", "Votre file de téléchargements est vide", "La coda dei download è vuota", "A letöltési sor üres" },
    { "Open a game and select Download to add its torrent.", "Abra um jogo e selecione Baixar para adicionar o torrent.", "Abre un juego y elige Descargar para añadir su torrent.", "Torrent'ini eklemek için bir oyun aç ve İndir'i seç.", "Ouvrez un jeu et choisissez Télécharger pour ajouter son torrent.", "Apri un gioco e scegli Scarica per aggiungere il torrent.", "Nyiss meg egy játékot, és válaszd a Letöltést a torrent hozzáadásához." },
    { "size pending", "tamanho pendente", "tamaño pendiente", "boyut bekleniyor", "taille en attente", "dimensione in attesa", "méret függőben" },
    { "{0} peers", "{0} peers", "{0} pares", "{0} eş", "{0} pairs", "{0} peer", "{0} peer" },
    { "Pause / Resume", "Pausar / Retomar", "Pausar / Reanudar", "Duraklat / Sürdür", "Pause / Reprendre", "Pausa / Riprendi", "Szünet / Folytatás" },
    { "Pause", "Pausar", "Pausar", "Duraklat", "Pause", "Pausa", "Szünet" },
    { "Resume", "Retomar", "Reanudar", "Sürdür", "Reprendre", "Riprendi", "Folytatás" },
    { "Install", "Instalar", "Instalar", "Yükle", "Installer", "Installa", "Telepítés" },
    { "Cancel", "Cancelar", "Cancelar", "İptal", "Annuler", "Annulla", "Mégse" },
    { "Delete", "Excluir", "Eliminar", "Sil", "Supprimer", "Elimina", "Törlés" },
    { "Select", "Selecionar", "Seleccionar", "Seç", "Sélectionner", "Seleziona", "Kiválasztás" },
    { "Queued", "Na fila", "En cola", "Sırada", "En attente", "In coda", "Sorban áll" },
    { "Downloading", "Baixando", "Descargando", "İndiriliyor", "Téléchargement", "Download in corso", "Letöltés" },
    { "Pausing", "Pausando", "Pausando", "Duraklatılıyor", "Mise en pause", "Messa in pausa", "Szüneteltetés" },
    { "Paused", "Pausado", "En pausa", "Duraklatıldı", "En pause", "In pausa", "Szünetel" },
    { "Complete", "Concluído", "Completado", "Tamamlandı", "Terminé", "Completato", "Kész" },
    { "Failed", "Falhou", "Error", "Başarısız", "Échec", "Non riuscito", "Sikertelen" },
    { "Cancelled", "Cancelado", "Cancelado", "İptal edildi", "Annulé", "Annullato", "Megszakítva" },
    { "Remove download", "Remover download", "Quitar descarga", "İndirmeyi kaldır", "Retirer le téléchargement", "Rimuovi download", "Letöltés eltávolítása" },
    { "Remove and keep files", "Remover e manter arquivos", "Quitar y conservar archivos", "Dosyaları koruyarak kaldır", "Retirer et garder les fichiers", "Rimuovi e conserva i file", "Eltávolítás a fájlok megtartásával" },
    { "Remove and delete files", "Remover e excluir arquivos", "Quitar y borrar archivos", "Dosyalarla birlikte kaldır", "Retirer et supprimer les fichiers", "Rimuovi ed elimina i file", "Eltávolítás a fájlok törlésével" },

    // BG worker
    { "Users reported crashes on PS4 14.02 in earlier versions. Use in-app downloads.", "Houve relatos de falhas no PS4 14.02 em versões anteriores. Baixe pelo app.", "Se notificaron fallos en PS4 14.02 con versiones anteriores. Descarga desde la app.", "PS4 14.02'de önceki sürümlerde çökmeler bildirildi. Uygulama içinden indir.", "Des plantages ont été signalés sur PS4 14.02 avec d’anciennes versions. Téléchargez dans l’appli.", "Segnalati arresti anomali su PS4 14.02 con versioni precedenti. Scarica dall’app.", "Korábbi verziókban felhasználók összeomlásokat jeleztek PS4 14.02 alatt. Használja az alkalmazáson belüli letöltéseket." },
    { "The BG worker has no screen. Open NULL_store and go to Downloads.", "O serviço não tem tela. Abra o NULL_store e vá em Downloads.", "El servicio no tiene pantalla. Abre NULL_store y ve a Descargas.", "Hizmetin ekranı yok. NULL_store’u aç ve İndirmeler’e git.", "Le service n’a pas d’écran. Ouvrez NULL_store, puis Téléchargements.", "Il servizio non ha una schermata. Apri NULL_store e vai a Download.", "A BG workernek nincs képernyője. Nyissa meg a NULL_store-t, és lépjen a Letöltésekre." },
    { "BG worker", "Serviço em segundo plano", "Servicio en segundo plano", "Arka plan hizmeti", "Service en arrière-plan", "Servizio in background", "BG worker" },
    { "NULL_store BG worker", "Serviço em segundo plano do NULL_store", "Servicio en segundo plano de NULL_store", "NULL_store arka plan hizmeti", "Service en arrière-plan de NULL_store", "Servizio in background di NULL_store", "NULL_store BG worker" },
    { "Install BG worker", "Instalar serviço em segundo plano", "Instalar servicio en segundo plano", "Arka plan hizmetini yükle", "Installer le service en arrière-plan", "Installa servizio in background", "BG worker telepítése" },
    { "Start BG worker", "Iniciar serviço em segundo plano", "Iniciar servicio en segundo plano", "Arka plan hizmetini başlat", "Démarrer le service en arrière-plan", "Avvia servizio in background", "BG worker indítása" },
    { "Stop BG worker", "Parar serviço em segundo plano", "Detener servicio en segundo plano", "Arka plan hizmetini durdur", "Arrêter le service en arrière-plan", "Arresta servizio in background", "BG worker leállítása" },
    { "Update BG worker", "Atualizar serviço em segundo plano", "Actualizar servicio en segundo plano", "Arka plan hizmetini güncelle", "Mettre à jour le service en arrière-plan", "Aggiorna servizio in background", "BG worker frissítése" },
    { "Update and start BG worker", "Atualizar e iniciar serviço em segundo plano", "Actualizar e iniciar servicio en segundo plano", "Arka plan hizmetini güncelle ve başlat", "Mettre à jour et démarrer le service en arrière-plan", "Aggiorna e avvia il servizio in background", "BG worker frissítése és indítása" },
    { "Repair and start BG worker", "Reparar e iniciar serviço em segundo plano", "Reparar e iniciar servicio en segundo plano", "Arka plan hizmetini onar ve başlat", "Réparer et démarrer le service en arrière-plan", "Ripara e avvia il servizio in background", "BG worker javítása és indítása" },
    { "Reinstall BG worker", "Reinstalar serviço em segundo plano", "Reinstalar servicio en segundo plano", "Arka plan hizmetini yeniden yükle", "Réinstaller le service en arrière-plan", "Reinstalla servizio in background", "BG worker újratelepítése" },
    { "Uninstall BG worker", "Desinstalar serviço em segundo plano", "Desinstalar servicio en segundo plano", "Arka plan hizmetini kaldır", "Désinstaller le service en arrière-plan", "Disinstalla servizio in background", "BG worker eltávolítása" },
    { "Test torrent connection", "Testar conexão torrent", "Probar conexión torrent", "Torrent bağlantısını test et", "Tester la connexion torrent", "Prova connessione torrent", "Torrentkapcsolat tesztelése" },
    { "Uninstall BG worker?", "Desinstalar o serviço em segundo plano?", "¿Desinstalar el servicio en segundo plano?", "Arka plan hizmeti kaldırılsın mı?", "Désinstaller le service en arrière-plan ?", "Disinstallare il servizio in background?", "Eltávolítja a BG workert?" },
    { "Your files and queue are saved. With the worker uninstalled, downloads continue only while NULL_store is open.", "Arquivos e fila salvos. Sem o serviço instalado, os downloads continuam só enquanto o NULL_store estiver aberto.", "Tus archivos y tu cola están guardados. Sin el servicio instalado, las descargas solo continúan mientras NULL_store esté abierto.", "Dosyaların ve kuyruğun kaydedildi. Hizmet kaldırıldığında indirmeler yalnızca NULL_store açıkken devam eder.", "Vos fichiers et votre file sont enregistrés. Sans le service installé, les téléchargements ne continuent que si NULL_store reste ouvert.", "File e coda sono salvati. Senza il servizio installato, i download continuano solo se NULL_store resta aperto.", "A fájljai és a sora mentve. A BG worker nélkül a letöltések csak addig folytatódnak, amíg a NULL_store nyitva van." },
    { "Starting BG worker", "Iniciando serviço em segundo plano", "Iniciando servicio en segundo plano", "Arka plan hizmeti başlatılıyor", "Démarrage du service en arrière-plan", "Avvio del servizio in background", "BG worker indítása" },
    { "Saving your queue and checking the BG worker…", "Salvando a fila e verificando o serviço…", "Guardando la cola y comprobando el servicio…", "Sıra kaydediliyor ve arka plan hizmeti denetleniyor…", "Enregistrement de la file et vérification du service…", "Salvataggio della coda e verifica del servizio…", "A sor mentése és a BG worker ellenőrzése…" },
    { "Checking BG worker…", "Verificando serviço em segundo plano…", "Comprobando servicio en segundo plano…", "Arka plan hizmeti denetleniyor…", "Vérification du service en arrière-plan…", "Verifica del servizio in background…", "BG worker ellenőrzése…" },
    { "Could not check the BG worker.", "Não foi possível verificar o serviço em segundo plano.", "No se pudo comprobar el servicio en segundo plano.", "Arka plan hizmeti denetlenemedi.", "Impossible de vérifier le service en arrière-plan.", "Verifica del servizio in background non riuscita.", "A BG workert nem sikerült ellenőrizni." },
    { "Installing BG worker…", "Instalando serviço em segundo plano…", "Instalando servicio en segundo plano…", "Arka plan hizmeti yükleniyor…", "Installation du service en arrière-plan…", "Installazione del servizio in background…", "BG worker telepítése…" },
    { "Uninstalling BG worker…", "Desinstalando serviço em segundo plano…", "Desinstalando servicio en segundo plano…", "Arka plan hizmeti kaldırılıyor…", "Désinstallation du service en arrière-plan…", "Disinstallazione del servizio in background…", "BG worker eltávolítása…" },
    { "Stopping BG worker…", "Parando serviço em segundo plano…", "Deteniendo servicio en segundo plano…", "Arka plan hizmeti durduruluyor…", "Arrêt du service en arrière-plan…", "Arresto del servizio in background…", "BG worker leállítása…" },
    { "Keep downloads running after closing NULL_store.", "Continue baixando após fechar o NULL_store.", "Sigue descargando tras cerrar NULL_store.", "NULL_store kapandıktan sonra indirmelere devam et.", "Continuez à télécharger après avoir fermé NULL_store.", "Continua a scaricare dopo aver chiuso NULL_store.", "A letöltések a NULL_store bezárása után is futnak tovább." },
    { "Not installed.", "Não instalado.", "Sin instalar.", "Yüklü değil.", "Non installé.", "Non installato.", "Nincs telepítve." },
    { "Running.", "Em execução.", "En marcha.", "Çalışıyor.", "En cours.", "In esecuzione.", "Fut." },
    { "Running. You can close NULL_store.", "Em execução. Você pode fechar o NULL_store.", "En marcha. Puedes cerrar NULL_store.", "Çalışıyor. NULL_store'u kapatabilirsin.", "En cours. Vous pouvez fermer NULL_store.", "In esecuzione. Puoi chiudere NULL_store.", "Fut. Bezárhatja a NULL_store-t." },
    { "Ready to start.", "Pronto para iniciar.", "Listo para iniciar.", "Başlatmaya hazır.", "Prêt à démarrer.", "Pronto per l'avvio.", "Készen áll az indításra." },
    { "An update is available.", "Há uma atualização disponível.", "Hay una actualización disponible.", "Güncelleme mevcut.", "Une mise à jour est disponible.", "È disponibile un aggiornamento.", "Frissítés érhető el." },
    { "Could not verify the installed version.", "Não foi possível verificar a versão instalada.", "No se pudo verificar la versión instalada.", "Yüklü sürüm doğrulanamadı.", "Impossible de vérifier la version installée.", "Impossibile verificare la versione installata.", "A telepített verziót nem sikerült ellenőrizni." },
    { "Repair the BG worker to resume background downloads.", "Repare o serviço para retomar os downloads em segundo plano.", "Repara el servicio para reanudar las descargas en segundo plano.", "Arka planda indirmeye devam etmek için hizmeti onar.", "Réparez le service pour reprendre les téléchargements en arrière-plan.", "Ripara il servizio per riprendere i download in background.", "A háttérletöltések folytatásához javítsa meg a BG workert." },
    { "Startup failed. Update NULL_store to try again.", "Falha ao iniciar. Atualize o NULL_store para tentar de novo.", "Error al iniciar. Actualiza NULL_store para volver a intentarlo.", "Başlatılamadı. Tekrar denemek için NULL_store'u güncelle.", "Échec du démarrage. Mettez NULL_store à jour pour réessayer.", "Avvio non riuscito. Aggiorna NULL_store per riprovare.", "Az indítás sikertelen. Próbálkozáshoz frissítse a NULL_store-t." },
    { "Install the BG worker to try again.", "Instale o serviço em segundo plano para tentar de novo.", "Instala el servicio en segundo plano para volver a intentarlo.", "Tekrar denemek için arka plan hizmetini yükle.", "Installez le service en arrière-plan pour réessayer.", "Installa il servizio in background per riprovare.", "Próbálkozáshoz telepítse a BG workert." },
    { "The BG worker will start after installation.", "O serviço em segundo plano será iniciado após a instalação.", "El servicio en segundo plano se iniciará tras la instalación.", "Arka plan hizmeti yüklemeden sonra başlatılacak.", "Le service en arrière-plan démarrera après l'installation.", "Il servizio in background si avvierà dopo l'installazione.", "A BG worker a telepítés után indul." },
    { "Close this window, then press L3 to start the BG worker.", "Feche esta janela e pressione L3 para iniciar o serviço em segundo plano.", "Cierra esta ventana y pulsa L3 para iniciar el servicio en segundo plano.", "Bu pencereyi kapat ve arka plan hizmetini başlatmak için L3'e bas.", "Fermez cette fenêtre et appuyez sur L3 pour démarrer le service en arrière-plan.", "Chiudi questa finestra e premi L3 per avviare il servizio in background.", "Zárja be ezt az ablakot, majd nyomja meg az L3 gombot a BG worker indításához." },
    { "BG worker started. You can close NULL_store.", "Serviço em segundo plano iniciado. Você pode fechar o NULL_store.", "Servicio en segundo plano iniciado. Puedes cerrar NULL_store.", "Arka plan hizmeti başlatıldı. NULL_store'u kapatabilirsin.", "Service en arrière-plan démarré. Vous pouvez fermer NULL_store.", "Servizio in background avviato. Puoi chiudere NULL_store.", "A BG worker elindult. Bezárhatja a NULL_store-t." },
    { "BG worker started.", "Serviço em segundo plano iniciado.", "Servicio en segundo plano iniciado.", "Arka plan hizmeti başlatıldı.", "Service en arrière-plan démarré.", "Servizio in background avviato.", "A BG worker elindult." },
    { "BG worker stopped. Downloads continue only while NULL_store is open.", "Serviço em segundo plano parado. Os downloads continuam só enquanto o NULL_store estiver aberto.", "Servicio en segundo plano detenido. Las descargas solo continúan mientras NULL_store esté abierto.", "Arka plan hizmeti durdu. İndirmeler yalnızca NULL_store açıkken devam eder.", "Service en arrière-plan arrêté. Les téléchargements ne continuent que si NULL_store reste ouvert.", "Servizio in background fermato. I download continuano solo se NULL_store resta aperto.", "A BG worker leállt. A letöltések csak addig folytatódnak, amíg a NULL_store nyitva van." },
    { "BG worker removed. Your downloads are saved.", "Serviço em segundo plano removido. Seus downloads foram salvos.", "Servicio en segundo plano eliminado. Se han guardado tus descargas.", "Arka plan hizmeti kaldırıldı. İndirmelerin kaydedildi.", "Service en arrière-plan désinstallé. Vos téléchargements sont conservés.", "Servizio in background rimosso. I tuoi download sono salvati.", "A BG worker eltávolítva. A letöltései meg vannak őrizve." },
    { "Stop the BG worker before updating it.", "Pare o serviço em segundo plano antes de atualizar.", "Detén el servicio en segundo plano antes de actualizarlo.", "Güncellemeden önce arka plan hizmetini durdur.", "Arrêtez le service en arrière-plan avant de le mettre à jour.", "Arresta il servizio in background prima di aggiornarlo.", "Frissítés előtt állítsa le a BG workert." },
    { "Open Downloads and press L3 to set up the BG worker.", "Abra Downloads e pressione L3 para configurar o serviço em segundo plano.", "Abre Descargas y pulsa L3 para configurar el servicio en segundo plano.", "Arka plan hizmetini ayarlamak için İndirmeler'i açıp L3'e bas.", "Ouvrez Téléchargements et appuyez sur L3 pour configurer le service en arrière-plan.", "Apri Download e premi L3 per configurare il servizio in background.", "Nyissa meg a Letöltéseket, és nyomja meg az L3 gombot a BG worker beállításához." },
    { "The last worker start did not finish. Try again, or reinstall the worker from this menu.", "A última inicialização do serviço em segundo plano não terminou. Reinicie o PS4 e tente de novo.", "El último inicio del servicio en segundo plano no terminó. Reinicia la PS4 e inténtalo de nuevo.", "Arka plan hizmetinin son başlatması tamamlanmadı. PS4'ü yeniden başlat ve tekrar dene.", "Le dernier démarrage du service en arrière-plan ne s'est pas terminé. Redémarrez la PS4 et réessayez.", "L'ultimo avvio del servizio in background non è terminato. Riavvia la PS4 e riprova.", "A BG worker utolsó indítása nem fejeződött be. Indítsa újra a PS4-et, és próbálja újra." },
    { "Could not read the worker start history. Restart the PS4 and try again.", "Não foi possível ler o histórico de inicialização do serviço em segundo plano. Reinicie o PS4 e tente de novo.", "No se pudo leer el historial de inicio del servicio en segundo plano. Reinicia la PS4 e inténtalo de nuevo.", "Arka plan hizmetinin başlatma geçmişi okunamadı. PS4'ü yeniden başlat ve tekrar dene.", "Impossible de lire l'historique de démarrage du service en arrière-plan. Redémarrez la PS4 et réessayez.", "Impossibile leggere la cronologia di avvio del servizio in background. Riavvia la PS4 e riprova.", "Nem sikerült olvasni a BG worker indítási előzményeit. Indítsa újra a PS4-et, és próbálja újra." },
    { "BG worker is starting. Try again shortly.", "O serviço em segundo plano está iniciando. Tente de novo em instantes.", "El servicio en segundo plano se está iniciando. Inténtalo en un momento.", "Arka plan hizmeti başlatılıyor. Biraz sonra tekrar dene.", "Le service en arrière-plan démarre. Réessayez dans un instant.", "Il servizio in background si sta avviando. Riprova tra poco.", "A BG worker indul. Próbálja újra hamarosan." },

    { "Could not start the installer. Restart NULL_store.", "Não foi possível iniciar o instalador. Reinicie o NULL_store.", "No se pudo iniciar el instalador. Reinicia NULL_store.", "Yükleyici başlatılamadı. NULL_store'u yeniden başlat.", "Impossible de lancer le programme d’installation. Redémarrez NULL_store.", "Impossibile avviare il programma di installazione. Riavvia NULL_store.", "A telepítőt nem sikerült elindítani. Indítsa újra a NULL_store-t." },

    // Install
    { "Retry", "Tentar de novo", "Reintentar", "Yeniden dene", "Réessayer", "Riprova", "Újra" },
    { "New installation", "Nova instalação", "Nueva instalación", "Yeni kurulum", "Nouvelle installation", "Nuova installazione", "Új telepítés" },
    { "Start a new installation?", "Iniciar uma nova instalação?", "¿Iniciar una nueva instalación?", "Yeni bir kurulum başlatılsın mı?", "Démarrer une nouvelle installation ?", "Avviare una nuova installazione?", "Új telepítést indít?" },
    { "Check PS4 Notifications. Continue only if the previous installation was cancelled or removed. Your downloaded file will be kept.", "Confira as notificações do PS4. Continue apenas se a instalação anterior foi cancelada ou removida. O arquivo baixado será mantido.", "Revisa las notificaciones de PS4. Continúa solo si la instalación anterior se canceló o se eliminó. Se conservará el archivo descargado.", "PS4 bildirimlerini kontrol et. Yalnızca önceki kurulum iptal edildiyse veya kaldırıldıysa devam et. İndirdiğin dosya korunacak.", "Consultez les notifications PS4. Continuez uniquement si l’installation précédente a été annulée ou supprimée. Le fichier téléchargé sera conservé.", "Controlla le notifiche della PS4. Continua solo se l’installazione precedente è stata annullata o rimossa. Il file scaricato verrà conservato.", "Ellenőrizze a PS4 értesítéseit. Csak akkor folytassa, ha az előző telepítés meg lett szakítva vagy el lett távolítva. A letöltött fájl megmarad." },
    { "Check the download folder before trying again.", "Verifique a pasta de download antes de tentar de novo.", "Comprueba la carpeta de descarga antes de volver a intentarlo.", "Tekrar denemeden önce indirme klasörünü kontrol et.", "Vérifiez le dossier de téléchargement avant de réessayer.", "Controlla la cartella di download prima di riprovare.", "Próbálkozás előtt ellenőrizze a letöltési mappát." },
    { "The package has changed. Check the download before installing.", "O pacote mudou. Verifique o download antes de instalar.", "El paquete ha cambiado. Revisa la descarga antes de instalarlo.", "Paket değişti. Kurmadan önce indirmeyi kontrol et.", "Le paquet a changé. Vérifiez le téléchargement avant l’installation.", "Il pacchetto è cambiato. Controlla il download prima di installarlo.", "A csomag megváltozott. Telepítés előtt ellenőrizze a letöltést." },
    { "System installation needs attention ({0}). See installer.log for details.", "Verifique a instalação no PS4 ({0}). Consulte installer.log para ver detalhes.", "Revisa la instalación en PS4 ({0}). Consulta installer.log para más detalles.", "PS4 kurulumunu kontrol et ({0}). Ayrıntılar için installer.log dosyasına bak.", "Vérifiez l’installation sur la PS4 ({0}). Consultez installer.log pour plus de détails.", "Controlla l’installazione sulla PS4 ({0}). Consulta installer.log per i dettagli.", "A rendszertelepítéshez beavatkozás kell ({0}). Részletek: installer.log." },
    { "Install downloaded packages", "Instalar pacotes baixados", "Instalar paquetes descargados", "İndirilen paketleri yükle", "Installer les paquets téléchargés", "Installa i pacchetti scaricati", "Letöltött csomagok telepítése" },
    { "Checking downloaded PKG files...", "Verificando arquivos PKG baixados...", "Comprobando archivos PKG descargados...", "İndirilen PKG dosyaları denetleniyor...", "Vérification des fichiers PKG téléchargés...", "Verifica dei file PKG scaricati...", "Letöltött PKG fájlok ellenőrzése..." },
    { "Choose a package. Install the base game before updates or DLC.", "Escolha um pacote. Instale o jogo base antes de atualizações ou DLC.", "Elige un paquete. Instala el juego base antes de actualizaciones o DLC.", "Bir paket seç. Güncelleme veya DLC'den önce ana oyunu yükle.", "Choisissez un paquet. Installez le jeu de base avant les mises à jour ou DLC.", "Scegli un pacchetto. Installa il gioco base prima di aggiornamenti o DLC.", "Válassz csomagot. Az alapjátékot telepítsd a frissítések és a DLC előtt." },
    { "Install selected package", "Instalar pacote selecionado", "Instalar paquete seleccionado", "Seçili paketi yükle", "Installer le paquet choisi", "Installa il pacchetto scelto", "Kiválasztott csomag telepítése" },
    { "Installed", "Instalado", "Instalado", "Yüklendi", "Installé", "Installato", "Telepítve" },
    { "Installing", "Instalando", "Instalando", "Yükleniyor", "Installation", "Installazione", "Telepítés" },
    { "Installing  {0}%", "Instalando  {0}%", "Instalando  {0}%", "Yükleniyor  %{0}", "Installation  {0} %", "Installazione  {0}%", "Telepítés  {0}%" },
    { "Ready to install", "Pronto para instalar", "Listo para instalar", "Yüklemeye hazır", "Prêt à installer", "Pronto da installare", "Telepítésre kész" },
    { "Preparing system installation", "Preparando a instalação no sistema", "Preparando la instalación en el sistema", "Sistem yüklemesi hazırlanıyor", "Préparation de l'installation", "Preparazione dell'installazione", "Rendszertelepítés előkészítése" },
    { "Registered with PS4 installer", "Registrado no instalador do PS4", "Registrado en el instalador de PS4", "PS4 yükleyicisine kaydedildi", "Enregistré auprès de l'installateur PS4", "Registrato nel programma di installazione PS4", "Átadva a PS4 telepítőjének" },
    { "Update package; base game required", "Pacote de atualização; requer o jogo base", "Paquete de actualización; requiere el juego base", "Güncelleme paketi; ana oyun gerekli", "Paquet de mise à jour ; jeu de base requis", "Pacchetto di aggiornamento; serve il gioco base", "Frissítőcsomag; alapjáték szükséges" },
    { "No complete .pkg files found. Archives must be extracted first.", "Nenhum arquivo .pkg completo encontrado. Arquivos compactados precisam ser extraídos antes.", "No se encontraron archivos .pkg completos. Primero hay que extraer los archivos comprimidos.", "Tam .pkg dosyası bulunamadı. Arşivler önce çıkarılmalı.", "Aucun fichier .pkg complet trouvé. Les archives doivent d'abord être extraites.", "Nessun file .pkg completo trovato. Gli archivi vanno prima estratti.", "Nincs teljes .pkg fájl. Az archívumokat előbb ki kell csomagolni." },

    // Settings
    { "Catalog source", "Fonte do catálogo", "Fuente del catálogo", "Katalog kaynağı", "Source du catalogue", "Fonte del catalogo", "Katalógus forrása" },
    { "Sort games by", "Ordenar jogos por", "Ordenar juegos por", "Oyunları sırala", "Trier les jeux par", "Ordina i giochi per", "Játékok rendezése" },
    { "Download location", "Local de download", "Ubicación de descarga", "İndirme konumu", "Emplacement de téléchargement", "Posizione dei download", "Letöltési hely" },
    { "Debrid service", "Serviço Debrid", "Servicio Debrid", "Debrid hizmeti", "Service Debrid", "Servizio Debrid", "Debrid szolgáltatás" },
    { "Debrid API key", "Chave de API do Debrid", "Clave API de Debrid", "Debrid API anahtarı", "Clé API Debrid", "Chiave API Debrid", "Debrid API-kulcs" },
    { "Torrent client", "Cliente torrent", "Cliente torrent", "Torrent istemcisi", "Client torrent", "Client torrent", "Torrent-kliens" },
    { "Active downloads", "Downloads ativos", "Descargas activas", "Etkin indirmeler", "Téléchargements actifs", "Download attivi", "Aktív letöltések" },
    { "Upload to peers", "Enviar para outros peers", "Enviar a otros peers", "Eşlere yükle", "Envoyer aux pairs", "Invia ai peer", "Feltöltés a peereknek" },
    { "Give up when no peers found", "Desistir se não houver peers", "Rendirse si no hay peers", "Eş bulunamazsa vazgeç", "Abandonner sans pairs", "Rinuncia se non ci sono peer", "Feladás, ha nincs peer" },
    { "Give up when no data arrives", "Desistir se não chegarem dados", "Rendirse si no llegan datos", "Veri gelmezse vazgeç", "Abandonner sans données", "Rinuncia se non arrivano dati", "Feladás, ha nem érkezik adat" },
    { "5 min", "5 min", "5 min", "5 dk", "5 min", "5 min", "5 perc" },
    { "10 min", "10 min", "10 min", "10 dk", "10 min", "10 min", "10 perc" },
    { "20 min", "20 min", "20 min", "20 dk", "20 min", "20 min", "20 perc" },
    { "30 min", "30 min", "30 min", "30 dk", "30 min", "30 min", "30 perc" },
    { "1 hour", "1 hora", "1 hora", "1 saat", "1 heure", "1 ora", "1 óra" },
    { "2 hours", "2 horas", "2 horas", "2 saat", "2 heures", "2 ore", "2 óra" },
    { "Seed when finished", "Semear ao terminar", "Compartir al terminar", "Bitince tohumla", "Partager à la fin", "Condividi al termine", "Megosztás befejezés után" },
    { "Download speed limit", "Limite de velocidade de download", "Límite de velocidad de descarga", "İndirme hızı sınırı", "Limite de vitesse de téléchargement", "Limite velocità di download", "Letöltési sebességkorlát" },
    { "Upload speed limit", "Limite de velocidade de upload", "Límite de velocidad de subida", "Yükleme hızı sınırı", "Limite de vitesse d'envoi", "Limite velocità di upload", "Feltöltési sebességkorlát" },
    { "Peer connections", "Conexões com peers", "Conexiones con peers", "Eş bağlantıları", "Connexions aux pairs", "Connessioni ai peer", "Peer-kapcsolatok" },
    { "DHT peer lookup", "Busca de peers por DHT", "Búsqueda de peers por DHT", "DHT ile eş arama", "Recherche de pairs par DHT", "Ricerca peer via DHT", "Peer-keresés DHT-val" },
    { "Port forwarding (NAT-PMP / UPnP)", "Redirecionamento de porta (NAT-PMP / UPnP)", "Redirección de puerto (NAT-PMP / UPnP)", "Port yönlendirme (NAT-PMP / UPnP)", "Redirection de port (NAT-PMP / UPnP)", "Inoltro porta (NAT-PMP / UPnP)", "Portátirányítás (NAT-PMP / UPnP)" },
    { "Encryption", "Criptografia", "Cifrado", "Şifreleme", "Chiffrement", "Crittografia", "Titkosítás" },
    { "On", "Ligado", "Activado", "Açık", "Activé", "Attivo", "Be" },
    { "Off  \xC2\xB7  download only", "Desligado  \xC2\xB7  só download", "Desactivado  \xC2\xB7  solo descarga", "Kapalı  \xC2\xB7  yalnızca indirme", "Désactivé  \xC2\xB7  téléchargement seul", "Disattivo  \xC2\xB7  solo download", "Ki  \xC2\xB7  csak letöltés" },
    { "Until ratio 1.0", "Até a proporção 1.0", "Hasta proporción 1.0", "1.0 orana kadar", "Jusqu'au ratio 1.0", "Fino al rapporto 1.0", "Arány 1,0-ig" },
    { "Until ratio 2.0", "Até a proporção 2.0", "Hasta proporción 2.0", "2.0 orana kadar", "Jusqu'au ratio 2.0", "Fino al rapporto 2.0", "Arány 2,0-ig" },
    { "For 30 minutes", "Por 30 minutos", "Durante 30 minutos", "30 dakika boyunca", "Pendant 30 minutes", "Per 30 minuti", "30 percig" },
    { "For 2 hours", "Por 2 horas", "Durante 2 horas", "2 saat boyunca", "Pendant 2 heures", "Per 2 ore", "2 óráig" },
    { "Unlimited", "Ilimitado", "Sin límite", "Sınırsız", "Illimité", "Illimitato", "Korlátlan" },
    { "Plain first", "Sem criptografia primeiro", "Sin cifrar primero", "Önce şifresiz", "D'abord en clair", "Prima in chiaro", "Először titkosítatlan" },
    { "Encrypted first", "Criptografado primeiro", "Cifrado primero", "Önce şifreli", "D'abord chiffré", "Prima cifrato", "Először titkosított" },
    { "Encrypted only", "Somente criptografado", "Solo cifrado", "Yalnızca şifreli", "Chiffré uniquement", "Solo cifrato", "Csak titkosított" },
    { "Upload", "Upload", "Subida", "Yükleme", "Envoi", "Upload", "Feltöltés" },
    { "Seeding", "Semeando", "Compartiendo", "Tohumlama", "Partage", "Condivisione", "Megosztás" },
    { "Open", "Abrir", "Abrir", "Aç", "Ouvrir", "Apri", "Megnyitás" },
    { "Could not save the torrent settings. Check storage permissions.", "Não foi possível salvar as configurações de torrent. Verifique o armazenamento.", "No se pudieron guardar los ajustes de torrent. Revisa el almacenamiento.", "Torrent ayarları kaydedilemedi. Depolamayı kontrol et.", "Impossible d'enregistrer les paramètres torrent. Vérifiez le stockage.", "Impossibile salvare le impostazioni torrent. Controlla la memoria.", "A torrent-beállításokat nem sikerült menteni. Ellenőrizd a tárhely jogosultságait." },
    { "Download method", "Método de download", "Método de descarga", "İndirme yöntemi", "Mode de téléchargement", "Metodo di download", "Letöltési mód" },
    { "Direct torrent", "Torrent direto", "Torrent directo", "Doğrudan torrent", "Torrent direct", "Torrent diretto", "Közvetlen torrent" },
    { "Always use Debrid", "Sempre usar Debrid", "Usar Debrid siempre", "Her zaman Debrid kullan", "Toujours utiliser Debrid", "Usa sempre Debrid", "Mindig Debrid használata" },
    { "Ask each time", "Perguntar sempre", "Preguntar cada vez", "Her seferinde sor", "Demander à chaque fois", "Chiedi ogni volta", "Minden alkalommal kérdezzen" },
    { "How do you want to download?", "Como você quer baixar?", "¿Cómo quieres descargar?", "Nasıl indirmek istersin?", "Comment télécharger ?", "Come vuoi scaricare?", "Hogyan szeretne letölteni?" },
    { "Applies to new downloads.", "Vale para novos downloads.", "Se aplica a nuevas descargas.", "Yeni indirmeler için geçerlidir.", "Pour les nouveaux téléchargements.", "Vale per i nuovi download.", "Az új letöltésekre vonatkozik." },
    { "Download from peers", "Baixar de outros usuários", "Descargar de otros usuarios", "Eşlerden indir", "Télécharger auprès des pairs", "Scarica dagli altri peer", "Letöltés partnerektől" },
    { "Download through Debrid", "Baixar pelo Debrid", "Descargar con Debrid", "Debrid ile indir", "Télécharger via Debrid", "Scarica tramite Debrid", "Letöltés Debriden keresztül" },
    { "Set up Debrid", "Configurar Debrid", "Configurar Debrid", "Debrid'i ayarla", "Configurer Debrid", "Configura Debrid", "Debrid beállítása" },
    { "Provider and API key required", "É preciso um provedor e uma chave API", "Se necesita un proveedor y una clave API", "Sağlayıcı ve API anahtarı gerekli", "Service et clé API requis", "Servizio e chiave API richiesti", "Szolgáltató és API-kulcs szükséges" },
    { "Use your configured Debrid provider", "Usar o serviço Debrid configurado", "Usar el servicio Debrid configurado", "Ayarlanan Debrid hizmetini kullan", "Utiliser le service Debrid configuré", "Usa il servizio Debrid configurato", "A beállított Debrid-szolgáltató használata" },
    { "Choose before adding a download", "Escolher antes de adicionar à fila", "Elegir antes de añadir a la cola", "İndirmeyi eklemeden önce seç", "Choisir avant la mise en file", "Scegli prima di aggiungere alla coda", "Válasszon a letöltés hozzáadása előtt" },
    { "Official artwork", "Arte oficial", "Arte oficial", "Resmi görseller", "Visuels officiels", "Grafica ufficiale", "Hivatalos borítók" },
    { "Refresh catalogue", "Atualizar catálogo", "Actualizar catálogo", "Kataloğu yenile", "Actualiser le catalogue", "Aggiorna catalogo", "Katalógus frissítése" },
    { "Choose a service first", "Escolha um serviço primeiro", "Elige primero un servicio", "Önce bir hizmet seç", "Choisissez d'abord un service", "Scegli prima un servizio", "Előbb válassz szolgáltatást" },
    { "Not set", "Não definida", "Sin definir", "Ayarlanmadı", "Non définie", "Non impostata", "Nincs megadva" },
    { "Saved", "Salva", "Guardada", "Kaydedildi", "Enregistrée", "Salvata", "Mentve" },
    { "On  \xC2\xB7  official icons", "Ligado  \xC2\xB7  ícones oficiais", "Activado  \xC2\xB7  iconos oficiales", "Açık  \xC2\xB7  resmi simgeler", "Activé  \xC2\xB7  icônes officielles", "Attivo  \xC2\xB7  icone ufficiali", "Be  \xC2\xB7  hivatalos ikonok" },
    { "Off  \xC2\xB7  source covers", "Desligado  \xC2\xB7  capas das fontes", "Desactivado  \xC2\xB7  portadas de las fuentes", "Kapalı  \xC2\xB7  kaynak kapakları", "Désactivé  \xC2\xB7  jaquettes des sources", "Disattivo  \xC2\xB7  copertine delle fonti", "Ki  \xC2\xB7  forrás borítói" },
    { "Change", "Alterar", "Cambiar", "Değiştir", "Modifier", "Modifica", "Módosítás" },
    { "Close", "Fechar", "Cerrar", "Kapat", "Fermer", "Chiudi", "Bezárás" },
    { "Refresh now", "Atualizar agora", "Actualizar ahora", "Şimdi yenile", "Actualiser", "Aggiorna ora", "Frissítés most" },
    { "Turn on / off", "Ligar / desligar", "Activar / desactivar", "Aç / kapat", "Activer / désactiver", "Attiva / disattiva", "Be / ki" },
    { "Enter key", "Digitar chave", "Introducir clave", "Anahtarı gir", "Saisir la clé", "Inserisci chiave", "Kulcs megadása" },
    { "Choose source", "Escolher fonte", "Elegir fuente", "Kaynak seç", "Choisir la source", "Scegli la fonte", "Forrás kiválasztása" },
    { "Choose order", "Escolher ordem", "Elegir orden", "Sırayı seç", "Choisir l'ordre", "Scegli l'ordine", "Sorrend kiválasztása" },
    { "Choose service", "Escolher serviço", "Elegir servicio", "Hizmet seç", "Choisir le service", "Scegli il servizio", "Szolgáltatás kiválasztása" },
    { "Use location", "Usar local", "Usar ubicación", "Konumu kullan", "Utiliser cet emplacement", "Usa posizione", "Hely használata" },
    { "Recently added", "Adicionados recentemente", "Añadidos recientemente", "Son eklenenler", "Ajoutés récemment", "Aggiunti di recente", "Legutóbb hozzáadott" },
    { "Title A-Z", "Título A-Z", "Título A-Z", "Başlık A-Z", "Titre A-Z", "Titolo A-Z", "Cím A-Z" },
    { "Release year", "Ano de lançamento", "Año de lanzamiento", "Çıkış yılı", "Année de sortie", "Anno di uscita", "Megjelenés éve" },
    { "Smallest first", "Menores primeiro", "Más pequeños primero", "Önce en küçük", "Plus petits d'abord", "Prima i più piccoli", "Legkisebb elöl" },
    { "All sources", "Todas as fontes", "Todas las fuentes", "Tüm kaynaklar", "Toutes les sources", "Tutte le fonti", "Minden forrás" },
    { "Off", "Desligado", "Desactivado", "Kapalı", "Désactivé", "Disattivo", "Ki" },
    { "Torrents download directly", "Torrents baixam diretamente", "Los torrents se descargan directamente", "Torrentler doğrudan iner", "Les torrents se téléchargent directement", "I torrent si scaricano direttamente", "A torrentek közvetlenül töltődnek le" },
    { "Get the API key of your account at the address shown, then enter it in Settings.", "Pegue a chave de API da sua conta no endereço indicado e digite-a em Configurações.", "Obtén la clave API de tu cuenta en la dirección indicada e introdúcela en Ajustes.", "Hesabının API anahtarını gösterilen adresten al, sonra Ayarlar'a gir.", "Récupérez la clé API de votre compte à l'adresse indiquée, puis saisissez-la dans Paramètres.", "Ottieni la chiave API del tuo account all'indirizzo indicato, poi inseriscila in Impostazioni.", "Kérd le a fiókod API-kulcsát a megjelenített címen, majd add meg a Beállításokban." },
    { "Choose download location", "Escolher local de download", "Elegir ubicación de descarga", "İndirme konumunu seç", "Choisir l'emplacement", "Scegli la posizione dei download", "Letöltési hely kiválasztása" },
    { "New downloads will use this location. Existing jobs stay where they are.", "Novos downloads usarão este local. Os atuais continuam onde estão.", "Las nuevas descargas usarán esta ubicación. Las actuales se quedan donde están.", "Yeni indirmeler bu konumu kullanır. Mevcut olanlar yerinde kalır.", "Les nouveaux téléchargements utiliseront cet emplacement. Les autres restent en place.", "I nuovi download useranno questa posizione. Quelli esistenti restano dove sono.", "Az új letöltések ezt a helyet használják. A meglévők a helyükön maradnak." },
    { "USB destinations are checked for write access when selected.", "Destinos USB são testados para gravação ao serem escolhidos.", "Los destinos USB se comprueban al elegirlos.", "USB hedefleri seçildiğinde yazma için denetlenir.", "Les destinations USB sont vérifiées lors de la sélection.", "Le destinazioni USB vengono verificate quando selezionate.", "Az USB-célok írhatóságát a kiválasztáskor ellenőrizzük." },
    { "New downloads: ", "Novos downloads: ", "Nuevas descargas: ", "Yeni indirmeler: ", "Nouveaux téléchargements : ", "Nuovi download: ", "Új letöltések: " },
    { "Internal storage", "Armazenamento interno", "Almacenamiento interno", "Dahili depolama", "Stockage interne", "Memoria interna", "Belső tárhely" },
    { "Bundled catalogue", "Catálogo incluído", "Catálogo incluido", "Dahili katalog", "Catalogue intégré", "Catalogo incluso", "Beépített katalógus" },
    { "Refreshing {0}", "Atualizando {0}", "Actualizando {0}", "{0} yenileniyor", "Actualisation de {0}", "Aggiornamento di {0}", "Frissítés: {0}" },
    { "{0} updated / {1} cached / {2} unavailable", "{0} atualizados / {1} em cache / {2} indisponíveis", "{0} actualizados / {1} en caché / {2} no disponibles", "{0} güncellendi / {1} önbellekte / {2} erişilemez", "{0} mis à jour / {1} en cache / {2} indisponibles", "{0} aggiornati / {1} in cache / {2} non disponibili", "{0} frissítve / {1} gyorsítótárból / {2} nem érhető el" },
    { "{0} updated / {1} cached / {2} unavailable | Saved catalogues retained", "{0} atualizados / {1} em cache / {2} indisponíveis | Catálogos salvos mantidos", "{0} actualizados / {1} en caché / {2} no disponibles | Catálogos guardados conservados", "{0} güncellendi / {1} önbellekte / {2} erişilemez | Kayıtlı kataloglar korundu", "{0} mis à jour / {1} en cache / {2} indisponibles | Catalogues enregistrés conservés", "{0} aggiornati / {1} in cache / {2} non disponibili | Cataloghi salvati mantenuti", "{0} frissítve / {1} gyorsítótárból / {2} nem érhető el | A mentett katalógusok megmaradtak" },
    { "Caching provider cover art | Catalogue ready to browse", "Salvando capas das fontes | Catálogo pronto", "Guardando portadas de las fuentes | Catálogo listo", "Kaynak kapakları kaydediliyor | Katalog hazır", "Mise en cache des jaquettes | Catalogue prêt", "Salvataggio delle copertine | Catalogo pronto", "Borítók gyorsítótárazása | A katalógus böngészhető" },
    { "Could not start the refresh. Try again.", "Não foi possível iniciar a atualização. Tente de novo.", "No se pudo iniciar la actualización. Inténtalo de nuevo.", "Yenileme başlatılamadı. Tekrar dene.", "Impossible de lancer l'actualisation. Réessayez.", "Impossibile avviare l'aggiornamento. Riprova.", "A frissítés nem indult el. Próbáld újra." },

    // Keyboard
    { "Search games", "Buscar jogos", "Buscar juegos", "Oyun ara", "Rechercher des jeux", "Cerca giochi", "Játékok keresése" },
    { "Game title", "Título do jogo", "Título del juego", "Oyun adı", "Titre du jeu", "Titolo del gioco", "Játék címe" },
    { "Paste or type the key", "Cole ou digite a chave", "Pega o escribe la clave", "Anahtarı yapıştır veya yaz", "Collez ou tapez la clé", "Incolla o digita la chiave", "Illeszd be vagy írd be a kulcsot" },
    { "Space", "Espaço", "Espacio", "Boşluk", "Espace", "Spazio", "Szóköz" },
    { "Done", "OK", "Listo", "Tamam", "OK", "Fine", "Kész" },

    // Notices
    { "Added to Downloads.", "Adicionado aos downloads.", "Añadido a descargas.", "İndirmelere eklendi.", "Ajouté aux téléchargements.", "Aggiunto ai download.", "Hozzáadva a letöltésekhez." },
    { "Added to Downloads as a direct torrent.", "Torrent direto adicionado aos downloads.", "Torrent directo añadido a descargas.", "Doğrudan torrent indirmelere eklendi.", "Torrent direct ajouté aux téléchargements.", "Torrent diretto aggiunto ai download.", "Közvetlen torrentként hozzáadva a Letöltésekhez." },
    { "Restored the existing download with its saved method and progress.", "Download restaurado com o método e o progresso salvos.", "Descarga restaurada con su método y progreso guardados.", "İndirme kayıtlı yöntem ve ilerlemeyle geri yüklendi.", "Téléchargement repris avec le mode et la progression enregistrés.", "Download ripristinato con il metodo e i progressi salvati.", "A meglévő letöltés visszaállítva a mentett móddal és állapottal." },
    { "Connect a controller to browse the catalog.", "Conecte um controle para navegar no catálogo.", "Conecta un mando para explorar el catálogo.", "Kataloğa göz atmak için bir kumanda bağla.", "Connectez une manette pour parcourir le catalogue.", "Collega un controller per sfogliare il catalogo.", "Csatlakoztass kontrollert a katalógus böngészéséhez." },
    { "Download removed. Its files are being deleted.", "Download removido. Os arquivos estão sendo excluídos.", "Descarga eliminada. Se están borrando sus archivos.", "İndirme kaldırıldı. Dosyaları siliniyor.", "Téléchargement retiré. Ses fichiers sont en cours de suppression.", "Download rimosso. I suoi file vengono eliminati.", "Letöltés eltávolítva. A fájljai törlődnek." },
    { "Refreshing the catalogue.", "Atualizando o catálogo.", "Actualizando el catálogo.", "Katalog yenileniyor.", "Actualisation du catalogue.", "Aggiornamento del catalogo.", "A katalógus frissül." },
    { "Debrid key saved.", "Chave Debrid salva.", "Clave Debrid guardada.", "Debrid anahtarı kaydedildi.", "Clé Debrid enregistrée.", "Chiave Debrid salvata.", "Debrid-kulcs mentve." },
    { "Debrid key removed.", "Chave Debrid removida.", "Clave Debrid eliminada.", "Debrid anahtarı kaldırıldı.", "Clé Debrid supprimée.", "Chiave Debrid rimossa.", "Debrid-kulcs törölve." },
    { "Could not save the Debrid key.", "Não foi possível salvar a chave Debrid.", "No se pudo guardar la clave Debrid.", "Debrid anahtarı kaydedilemedi.", "Impossible d'enregistrer la clé Debrid.", "Impossibile salvare la chiave Debrid.", "A Debrid-kulcs mentése nem sikerült." },
    { "Could not save settings. Check storage permissions.", "Não foi possível salvar as configurações. Verifique o armazenamento.", "No se pudieron guardar los ajustes. Revisa el almacenamiento.", "Ayarlar kaydedilemedi. Depolamayı kontrol et.", "Impossible d'enregistrer les paramètres. Vérifiez le stockage.", "Impossibile salvare le impostazioni. Controlla la memoria.", "A beállítások mentése nem sikerült. Ellenőrizd a tárhely jogosultságait." },
    { "Could not save favorites. Check storage permissions.", "Não foi possível salvar os favoritos. Verifique o armazenamento.", "No se pudieron guardar los favoritos. Revisa el almacenamiento.", "Favoriler kaydedilemedi. Depolamayı kontrol et.", "Impossible d'enregistrer les favoris. Vérifiez le stockage.", "Impossibile salvare i preferiti. Controlla la memoria.", "A kedvencek mentése nem sikerült. Ellenőrizd a tárhely jogosultságait." },
    { "Another PS4 dialog is open. Close it first.", "Outra janela do PS4 está aberta. Feche-a primeiro.", "Hay otra ventana del PS4 abierta. Ciérrala primero.", "Başka bir PS4 penceresi açık. Önce onu kapat.", "Une autre fenêtre PS4 est ouverte. Fermez-la d'abord.", "C'è un'altra finestra PS4 aperta. Chiudila prima.", "Egy másik PS4-párbeszédablak nyitva van. Előbb zárd be." },
    { "Already in Downloads. Resume the existing entry with X.", "Já está nos downloads. Retome o item existente com X.", "Ya está en descargas. Reanuda la entrada existente con X.", "Zaten indirmelerde. Mevcut kaydı X ile sürdür.", "Déjà dans les téléchargements. Reprenez l'entrée existante avec X.", "Già nei download. Riprendi la voce esistente con X.", "Már a letöltések között van. Folytasd a meglévőt az X gombbal." },
    { "Restored the existing download instead of adding a duplicate.", "O download existente foi restaurado em vez de duplicado.", "Se restauró la descarga existente en lugar de duplicarla.", "Kopya eklemek yerine mevcut indirme geri yüklendi.", "Le téléchargement existant a été restauré au lieu d'un doublon.", "È stato ripristinato il download esistente invece di duplicarlo.", "Duplikátum helyett a meglévő letöltés állt vissza." },
    { "Download history is full.", "O histórico de downloads está cheio.", "El historial de descargas está lleno.", "İndirme geçmişi dolu.", "L'historique des téléchargements est plein.", "La cronologia dei download è piena.", "A letöltési előzmények megteltek." },
    { "The source site did not answer. It may be busy. Try again in a moment.", "O site da fonte não respondeu. Pode estar ocupado. Tente de novo daqui a pouco.", "El sitio de la fuente no respondió. Puede estar saturado. Inténtalo de nuevo en un momento.", "Kaynak site yanıt vermedi. Meşgul olabilir. Biraz sonra tekrar dene.", "Le site source n'a pas répondu. Il est peut-être surchargé. Réessayez dans un instant.", "Il sito della fonte non ha risposto. Potrebbe essere occupato. Riprova tra poco.", "A forrásoldal nem válaszolt. Lehet, hogy foglalt. Próbálja újra egy kis idő múlva." },
    { "No public torrent link found on this game page.", "Nenhum link torrent público nesta página do jogo.", "No hay enlaces torrent públicos en esta página.", "Bu oyun sayfasında herkese açık torrent bağlantısı yok.", "Aucun lien torrent public sur la page de ce jeu.", "Nessun link torrent pubblico in questa pagina.", "Ezen a játékoldalon nincs nyilvános torrent link." },
    { "Download service could not start. Restart NULL_store and retry.", "O serviço de download não iniciou. Reinicie o NULL_store e tente de novo.", "El servicio de descargas no pudo iniciarse. Reinicia NULL_store y reinténtalo.", "İndirme hizmeti başlatılamadı. NULL_store'u yeniden başlatıp tekrar dene.", "Le service de téléchargement n'a pas démarré. Relancez NULL_store et réessayez.", "Il servizio di download non è partito. Riavvia NULL_store e riprova.", "A letöltő szolgáltatás nem indult el. Indítsd újra a NULL_store-t, és próbáld újra." },
    { "Download location saved. {0}", "Local de download salvo. {0}", "Ubicación de descarga guardada. {0}", "İndirme konumu kaydedildi. {0}", "Emplacement enregistré. {0}", "Posizione dei download salvata. {0}", "Letöltési hely mentve. {0}" },
    { "Could not save download location; check internal storage.", "Não foi possível salvar o local de download; verifique o armazenamento interno.", "No se pudo guardar la ubicación; revisa el almacenamiento interno.", "İndirme konumu kaydedilemedi; dahili depolamayı kontrol et.", "Impossible d'enregistrer l'emplacement ; vérifiez le stockage interne.", "Impossibile salvare la posizione; controlla la memoria interna.", "A letöltési hely mentése nem sikerült; ellenőrizd a belső tárhelyet." },
    { "Select a valid completed download first", "Selecione primeiro um download concluído", "Selecciona primero una descarga completada", "Önce tamamlanmış bir indirme seç", "Sélectionnez d'abord un téléchargement terminé", "Seleziona prima un download completato", "Előbb válassz egy érvényes, kész letöltést" },
    { "Already handed to the system installer. Check PS4 Notifications.", "Já foi enviado ao instalador do sistema. Veja as notificações do PS4.", "Ya se envió al instalador del sistema. Revisa las notificaciones del PS4.", "Zaten sistem yükleyicisine verildi. PS4 bildirimlerine bak.", "Déjà confié à l'installateur du système. Consultez les notifications PS4.", "Già affidato al programma di installazione. Controlla le notifiche PS4.", "Már átadva a rendszertelepítőnek. Nézd meg a PS4 értesítéseit." },

    // Download engine: phases and errors
    { "Fetching torrent file", "Obtendo o arquivo torrent", "Obteniendo el archivo torrent", "Torrent dosyası alınıyor", "Récupération du fichier torrent", "Recupero del file torrent", "Torrent fájl lekérése" },
    { "Queued with cached torrent file", "Na fila com o torrent salvo", "En cola con el torrent guardado", "Kayıtlı torrent ile sırada", "En attente avec le torrent enregistré", "In coda con il torrent salvato", "Sorban áll, gyorsítótárazott torrent fájllal" },
    { "Queued for resume", "Na fila para retomar", "En cola para reanudar", "Sürdürmek için sırada", "En attente de reprise", "In coda per riprendere", "Folytatásra vár" },
    { "Paused by you. Press X to resume.", "Pausado por você. Pressione X para retomar.", "Pausado por ti. Pulsa X para reanudar.", "Sen duraklattın. Sürdürmek için X'e bas.", "Mis en pause. Appuyez sur X pour reprendre.", "In pausa. Premi X per riprendere.", "Szüneteltetted. Az X gomb folytatja." },
    { "Pausing; keeping downloaded pieces", "Pausando; as partes baixadas são mantidas", "Pausando; se conservan las partes descargadas", "Duraklatılıyor; indirilen parçalar korunuyor", "Mise en pause ; les parties téléchargées sont conservées", "Pausa; le parti scaricate restano", "Szüneteltetés; a letöltött darabok megmaradnak" },
    { "Resuming saved download; checking existing pieces", "Retomando o download; verificando as partes existentes", "Reanudando la descarga; comprobando las partes existentes", "İndirme sürdürülüyor; mevcut parçalar denetleniyor", "Reprise du téléchargement ; vérification des parties", "Ripresa del download; verifica delle parti esistenti", "Mentett letöltés folytatása; meglévő darabok ellenőrzése" },
    { "Waiting to delete downloaded files", "Aguardando para excluir os arquivos", "Esperando para borrar los archivos", "Dosyaları silmek için bekleniyor", "En attente de suppression des fichiers", "In attesa di eliminare i file", "A letöltött fájlok törlésére vár" },
    { "Could not delete downloaded files: {0}", "Falha ao excluir os arquivos ({0}).", "No se pudieron borrar los archivos ({0}).", "Dosyalar silinemedi ({0}).", "Impossible de supprimer les fichiers ({0}).", "Impossibile eliminare i file ({0}).", "A letöltött fájlokat nem sikerült törölni: {0}" },
    { "Queue could not be saved to disk", "Não foi possível salvar a fila.", "No se pudo guardar la cola de descargas.", "İndirme kuyruğu kaydedilemedi.", "Impossible d’enregistrer la file d’attente.", "Impossibile salvare la coda dei download.", "A sort nem sikerült lemezre menteni" },
    { "File deletion is still in progress for this download.", "Os arquivos deste download ainda estão sendo excluídos.", "Todavía se están borrando los archivos de esta descarga.", "Bu indirmenin dosyaları hâlâ siliniyor.", "La suppression des fichiers de ce téléchargement est en cours.", "Eliminazione dei file di questo download in corso.", "Ennek a letöltésnek a fájltörlése még folyamatban van." },
    { "Deleting downloaded files", "Excluindo os arquivos baixados", "Borrando los archivos descargados", "İndirilen dosyalar siliniyor", "Suppression des fichiers téléchargés", "Eliminazione dei file scaricati", "Letöltött fájlok törlése" },
    { "Stopping before deleting downloaded files", "Parando antes de excluir os arquivos", "Deteniendo antes de borrar los archivos", "Dosyalar silinmeden önce durduruluyor", "Arrêt avant la suppression des fichiers", "Arresto prima di eliminare i file", "Leállítás a letöltött fájlok törlése előtt" },
    { "Removed; downloaded files deleted", "Removido; arquivos excluídos", "Eliminado; archivos borrados", "Kaldırıldı; dosyalar silindi", "Retiré ; fichiers supprimés", "Rimosso; file eliminati", "Eltávolítva; a letöltött fájlok törölve" },
    { "Cancelled; files kept on disk", "Cancelado; arquivos mantidos", "Cancelado; archivos conservados", "İptal edildi; dosyalar korundu", "Annulé ; fichiers conservés", "Annullato; file mantenuti", "Megszakítva; a fájlok a lemezen maradtak" },
    { "Waiting for peers. Will retry automatically.", "Aguardando peers. Nova tentativa automática.", "Esperando pares. Reintento automático.", "Eşler bekleniyor. Otomatik olarak tekrar denenecek.", "En attente de pairs. Nouvel essai automatique.", "In attesa di peer. Nuovo tentativo automatico.", "Partnerekre várakozás. Automatikusan újrapróbálkozik." },
    { "No peers answered. Retry later or try another source.", "Nenhum peer respondeu. Tente mais tarde ou use outra fonte.", "Ningún par respondió. Reinténtalo más tarde o usa otra fuente.", "Hiçbir eş yanıt vermedi. Sonra tekrar dene ya da başka bir kaynak kullan.", "Aucun pair n'a répondu. Réessayez plus tard ou choisissez une autre source.", "Nessun peer ha risposto. Riprova più tardi o usa un'altra fonte.", "Egy peer sem válaszolt. Próbáld később, vagy válassz másik forrást." },
    { "The source site did not send the torrent file. It may be busy. Try again in a moment.", "O site da fonte não enviou o arquivo torrent. Pode estar ocupado. Tente de novo daqui a pouco.", "El sitio de la fuente no envió el archivo torrent. Puede estar saturado. Inténtalo de nuevo en un momento.", "Kaynak site torrent dosyasını göndermedi. Meşgul olabilir. Biraz sonra tekrar dene.", "Le site source n'a pas envoyé le fichier torrent. Il est peut-être surchargé. Réessayez dans un instant.", "Il sito della fonte non ha inviato il file torrent. Potrebbe essere occupato. Riprova tra poco.", "A forrásoldal nem küldte el a torrentfájlt. Lehet, hogy foglalt. Próbálja újra egy kis idő múlva." },
    { "Download complete", "Download concluído", "Descarga completada", "İndirme tamamlandı", "Téléchargement terminé", "Download completato", "A letöltés kész" },
    { "Could not reach the torrent source. Press X to retry.", "Não foi possível acessar a fonte. Pressione X para tentar novamente.", "No se pudo conectar con la fuente del torrent. Pulsa X para reintentar.", "Torrent kaynağına ulaşılamadı. Tekrar denemek için X tuşuna basın.", "Source du torrent inaccessible. Appuyez sur X pour réessayer.", "Fonte del torrent non raggiungibile. Premi X per riprovare.", "A torrent forrása nem érhető el. Az X gomb újrapróbálja." },
    { "The source returned an invalid torrent file. Try another source or retry.", "A fonte retornou um torrent inválido. Tente novamente ou use outra fonte.", "La fuente devolvió un torrent no válido. Reintenta o usa otra fuente.", "Kaynak geçersiz bir torrent döndürdü. Tekrar deneyin veya başka bir kaynak seçin.", "La source a renvoyé un torrent invalide. Réessayez ou choisissez une autre source.", "La fonte ha restituito un torrent non valido. Riprova o scegli un’altra fonte.", "A forrás érvénytelen torrent fájlt küldött. Válassz másik forrást, vagy próbáld újra." },
    { "Could not fetch a torrent file. The source site may require a browser login.", "Não foi possível obter o arquivo torrent. O site pode exigir login no navegador.", "No se pudo obtener el archivo torrent. El sitio puede requerir iniciar sesión.", "Torrent dosyası alınamadı. Site tarayıcıda oturum açmayı gerektirebilir.", "Impossible d'obtenir le fichier torrent. Le site peut exiger une connexion.", "Impossibile ottenere il file torrent. Il sito potrebbe richiedere l'accesso.", "A torrent fájl lekérése nem sikerült. A forrásoldal böngészős bejelentkezést kérhet." },
    { "Disk write failed. Check free space.", "Falha ao gravar no disco. Verifique o espaço livre.", "Error al escribir en el disco. Revisa el espacio libre.", "Diske yazılamadı. Boş alanı kontrol et.", "Échec d'écriture sur le disque. Vérifiez l'espace libre.", "Scrittura su disco non riuscita. Controlla lo spazio libero.", "A lemezre írás nem sikerült. Ellenőrizd a szabad helyet." },
    { "Torrent download did not complete.", "O download do torrent não terminou.", "La descarga del torrent no terminó.", "Torrent indirmesi tamamlanmadı.", "Le téléchargement du torrent n'est pas terminé.", "Il download del torrent non è terminato.", "A torrent letöltése nem fejeződött be." },
    { "Duplicate torrent: using existing download #{0}", "Torrent duplicado: usando o download #{0}", "Torrent duplicado: se usa la descarga #{0}", "Yinelenen torrent: #{0} indirmesi kullanılıyor", "Torrent en double : téléchargement n°{0} utilisé", "Torrent duplicato: uso del download n. {0}", "Duplikált torrent: a meglévő #{0} letöltés használatban" },
    { "Connecting to peers: {0} connected, {1} known", "Conectando a peers: {0} conectados, {1} conhecidos", "Conectando con pares: {0} conectados, {1} conocidos", "Eşlere bağlanılıyor: {0} bağlı, {1} bilinen", "Connexion aux pairs : {0} connectés, {1} connus", "Connessione ai peer: {0} connessi, {1} noti", "Csatlakozás a peerekhez: {0} csatlakozott, {1} ismert" },
    { "Finding peers (trackers: {0} ok, {1} failing; {2})", "Procurando peers (trackers: {0} ok, {1} com falha; {2})", "Buscando pares (trackers: {0} ok, {1} con fallos; {2})", "Eşler aranıyor (izleyiciler: {0} tamam, {1} hatalı; {2})", "Recherche de pairs (trackers : {0} ok, {1} en échec ; {2})", "Ricerca di peer (tracker: {0} ok, {1} con errori; {2})", "Peerek keresése (trackerek: {0} rendben, {1} hibás; {2})" },
    { "Waiting for peers to send data: {0} connected, {1} choking us", "Aguardando dados dos peers: {0} conectados, {1} bloqueando", "Esperando datos de los pares: {0} conectados, {1} bloqueando", "Eşlerden veri bekleniyor: {0} bağlı, {1} engelliyor", "En attente de données : {0} pairs connectés, {1} bloquants", "In attesa di dati: {0} peer connessi, {1} bloccano", "Várakozás a peerek adataira: {0} csatlakozott, {1} visszatart" },
    { "Verifying saved pieces: {0}%", "Verificando partes salvas: {0}%", "Verificando partes guardadas: {0}%", "Kayıtlı parçalar doğrulanıyor: %{0}", "Vérification des parties enregistrées : {0} %", "Verifica delle parti salvate: {0}%", "Mentett darabok ellenőrzése: {0}%" },
    { "Checking files: {0}% (full scan)", "Verificando arquivos: {0}% (completo)", "Comprobando archivos: {0}% (completo)", "Dosyalar denetleniyor: %{0} (tam tarama)", "Vérification des fichiers : {0} % (complète)", "Verifica dei file: {0}% (completa)", "Fájlok ellenőrzése: {0}% (teljes vizsgálat)" },
    { "Existing data: {0}/{1} pieces verified", "Dados existentes: {0}/{1} partes verificadas", "Datos existentes: {0}/{1} partes verificadas", "Mevcut veri: {0}/{1} parça doğrulandı", "Données existantes : {0}/{1} parties vérifiées", "Dati esistenti: {0}/{1} parti verificate", "Meglévő adat: {0}/{1} darab ellenőrizve" },

    // Verifying and seeding a finished download
    { "Seed", "Compartilhar", "Compartir", "Paylaş", "Partager", "Condividi", "Megosztás" },
    { "Stop seeding", "Parar de compartilhar", "Dejar de compartir", "Paylaşımı durdur", "Arrêter le partage", "Ferma condivisione", "Megosztás leállítása" },
    { "Verify files", "Verificar arquivos", "Verificar archivos", "Dosyaları doğrula", "Vérifier les fichiers", "Verifica i file", "Fájlok ellenőrzése" },
    { "Seeding: {0} peers, {1} MB uploaded", "Semeando: {0} peers, {1} MB enviados", "Compartiendo: {0} pares, {1} MB subidos", "Paylaşılıyor: {0} eş, {1} MB gönderildi", "Partage : {0} pairs, {1} Mo envoyés", "Condivisione: {0} peer, {1} MB inviati", "Megosztás: {0} partner, {1} MB feltöltve" },
    { "Waiting to seed", "Aguardando para semear", "Esperando para compartir", "Paylaşım için bekleniyor", "En attente de partage", "In attesa di condividere", "Megosztásra várakozás" },
    { "Finished seeding. Thank you for sharing.", "Compartilhamento concluído. Obrigado por compartilhar.", "Se terminó de compartir. Gracias por compartir.", "Paylaşım tamamlandı. Paylaştığın için teşekkürler.", "Partage terminé. Merci d'avoir partagé.", "Condivisione terminata. Grazie per aver condiviso.", "A megosztás befejeződött. Köszönjük, hogy megosztotta." },
    { "Debrid downloads are not seeded.", "Downloads por Debrid não são compartilhados.", "Las descargas por Debrid no se comparten.", "Debrid indirmeleri paylaşılmaz.", "Les téléchargements Debrid ne sont pas partagés.", "I download Debrid non vengono condivisi.", "A Debrid-letöltések nincsenek megosztva." },
    { "Uploads are off in the torrent client settings.", "O envio está desativado nas configurações do cliente torrent.", "La subida está desactivada en los ajustes del cliente torrent.", "Torrent istemcisi ayarlarında gönderim kapalı.", "L'envoi est désactivé dans les réglages du client torrent.", "L'invio è disattivato nelle impostazioni del client torrent.", "A feltöltés ki van kapcsolva a torrent-kliens beállításaiban." },
    { "Could not start seeding. Check the network and try again.", "Não foi possível compartilhar. Verifique a rede e tente de novo.", "No se pudo compartir. Revisa la red e inténtalo de nuevo.", "Paylaşım başlatılamadı. Ağı denetleyip yeniden dene.", "Impossible de démarrer le partage. Vérifiez le réseau et réessayez.", "Impossibile avviare la condivisione. Controlla la rete e riprova.", "A megosztást nem sikerült elindítani. Ellenőrizze a hálózatot, és próbálja újra." },
    { "If this keeps failing, close this window, press R3 and verify the files.", "Se continuar falhando, feche esta janela, pressione R3 e verifique os arquivos.", "Si sigue fallando, cierra esta ventana, pulsa R3 y verifica los archivos.", "Hata sürerse bu pencereyi kapat, R3'e bas ve dosyaları doğrula.", "Si l'échec persiste, fermez cette fenêtre, appuyez sur R3 et vérifiez les fichiers.", "Se l'errore continua, chiudi questa finestra, premi R3 e verifica i file.", "Ha ez folyamatosan hibázik, zárja be ezt az ablakot, nyomja meg az R3 gombot, és ellenőrizze a fájlokat." },
    { "Not seeding", "Sem compartilhar", "Sin compartir", "Paylaşılmıyor", "Non partagé", "Non condiviso", "Nincs megosztás" },
    { "This download cannot be seeded.", "Este download não pode ser compartilhado.", "Esta descarga no se puede compartir.", "Bu indirme paylaşılamaz.", "Ce téléchargement ne peut pas être partagé.", "Questo download non può essere condiviso.", "Ezt a letöltést nem lehet megosztani." },
    { "To seed downloads, open Downloads and press L3 to update the BG worker.", "Para compartilhar downloads, abra Downloads e pressione L3 para atualizar o serviço.", "Para compartir descargas, abre Descargas y pulsa L3 para actualizar el servicio.", "İndirmeleri paylaşmak için İndirmeler'i aç ve arka plan hizmetini güncellemek üzere L3'e bas.", "Pour partager des téléchargements, ouvrez Téléchargements et appuyez sur L3 pour mettre à jour le service.", "Per condividere i download, apri Download e premi L3 per aggiornare il servizio.", "A letöltések megosztásához nyissa meg a Letöltéseket, és nyomja meg az L3 gombot a BG worker frissítéséhez." },
    { "Waiting to verify files", "Aguardando para verificar os arquivos", "Esperando para verificar los archivos", "Dosyaları doğrulamak için bekleniyor", "En attente de vérification des fichiers", "In attesa di verificare i file", "Fájlok ellenőrzésére várakozás" },
    { "Preparing the file check", "Preparando a verificação dos arquivos", "Preparando la verificación de archivos", "Dosya denetimi hazırlanıyor", "Préparation de la vérification des fichiers", "Preparazione della verifica dei file", "A fájlellenőrzés előkészítése" },
    { "Stopping the file check", "Parando a verificação dos arquivos", "Deteniendo la verificación de archivos", "Dosya denetimi durduruluyor", "Arrêt de la vérification des fichiers", "Arresto della verifica dei file", "A fájlellenőrzés leállítása" },
    { "Files verified. No damage found.", "Arquivos verificados. Nenhum dano encontrado.", "Archivos verificados. No hay daños.", "Dosyalar doğrulandı. Hasar bulunmadı.", "Fichiers vérifiés. Aucun dommage trouvé.", "File verificati. Nessun danno trovato.", "A fájlok ellenőrizve. Nincs sérülés." },
    { "Files repaired and verified.", "Arquivos reparados e verificados.", "Archivos reparados y verificados.", "Dosyalar onarıldı ve doğrulandı.", "Fichiers réparés et vérifiés.", "File riparati e verificati.", "A fájlok javítva és ellenőrizve." },
    { "Damaged files found. Downloading the affected parts again.", "Arquivos danificados. Baixando de novo as partes afetadas.", "Hay archivos dañados. Descargando de nuevo las partes afectadas.", "Hasarlı dosyalar bulundu. Etkilenen parçalar yeniden indiriliyor.", "Fichiers endommagés. Nouveau téléchargement des parties concernées.", "File danneggiati. Le parti interessate vengono riscaricate.", "Sérült fájlok találhatók. Az érintett részek újratöltése." },
    { "A downloaded file is missing or damaged. Verify the files to repair it.", "Um arquivo baixado está ausente ou danificado. Verifique os arquivos para repará-lo.", "Falta un archivo descargado o está dañado. Verifica los archivos para repararlo.", "İndirilen bir dosya eksik veya hasarlı. Onarmak için dosyaları doğrula.", "Un fichier téléchargé est manquant ou endommagé. Vérifiez les fichiers pour le réparer.", "Un file scaricato manca o è danneggiato. Verifica i file per ripararlo.", "Egy letöltött fájl hiányzik vagy sérült. A javításhoz ellenőrizze a fájlokat." },
    { "The torrent metadata is missing. Verify the files to restore it.", "Faltam os dados do torrent. Verifique os arquivos para restaurá-los.", "Faltan los datos del torrent. Verifica los archivos para restaurarlos.", "Torrent bilgileri eksik. Geri yüklemek için dosyaları doğrula.", "Les données du torrent sont manquantes. Vérifiez les fichiers pour les restaurer.", "Mancano i dati del torrent. Verifica i file per ripristinarli.", "A torrent metaadatai hiányoznak. A visszaállításhoz ellenőrizze a fájlokat." },
    { "Could not start the file check. Try again.", "Não foi possível iniciar a verificação. Tente de novo.", "No se pudo iniciar la verificación. Inténtalo de nuevo.", "Dosya denetimi başlatılamadı. Yeniden dene.", "Impossible de démarrer la vérification. Réessayez.", "Impossibile avviare la verifica. Riprova.", "A fájlellenőrzést nem sikerült elindítani. Próbálja újra." },
    { "Could not read the downloaded files. Check the download drive and try again.", "Não foi possível ler os arquivos baixados. Verifique a unidade e tente de novo.", "No se pudieron leer los archivos descargados. Revisa la unidad e inténtalo de nuevo.", "İndirilen dosyalar okunamadı. İndirme sürücüsünü denetleyip yeniden dene.", "Impossible de lire les fichiers téléchargés. Vérifiez le disque et réessayez.", "Impossibile leggere i file scaricati. Controlla l'unità e riprova.", "A letöltött fájlokat nem sikerült beolvasni. Ellenőrizze a letöltési meghajtót, és próbálja újra." },
    { "Could not prepare the damaged files for repair. Check the download drive and retry.", "Não foi possível preparar o reparo dos arquivos. Verifique a unidade e tente de novo.", "No se pudo preparar la reparación de los archivos. Revisa la unidad e inténtalo de nuevo.", "Hasarlı dosyalar onarıma hazırlanamadı. İndirme sürücüsünü denetleyip yeniden dene.", "Impossible de préparer la réparation des fichiers. Vérifiez le disque et réessayez.", "Impossibile preparare la riparazione dei file. Controlla l'unità e riprova.", "A sérült fájlokat nem sikerült javításra előkészíteni. Ellenőrizze a letöltési meghajtót, és próbálja újra." },
    { "Not enough memory for this transfer. Lower the active downloads in Settings and retry.", "Memória insuficiente para esta transferência. Reduza os downloads ativos nas configurações e tente de novo.", "No hay memoria suficiente para esta transferencia. Reduce las descargas activas en los ajustes y reintenta.", "Bu aktarım için yeterli bellek yok. Ayarlardan etkin indirme sayısını azaltıp yeniden dene.", "Mémoire insuffisante pour ce transfert. Réduisez les téléchargements actifs dans les réglages et réessayez.", "Memoria insufficiente per questo trasferimento. Riduci i download attivi nelle impostazioni e riprova.", "Nincs elég memória ehhez az átvitelhez. Csökkentse az aktív letöltések számát a beállításokban, és próbálja újra." },
    { "To verify files, open Downloads and press L3 to update the BG worker.", "Para verificar arquivos, abra Downloads e pressione L3 para atualizar o serviço.", "Para verificar archivos, abre Descargas y pulsa L3 para actualizar el servicio.", "Dosyaları doğrulamak için İndirmeler'i aç ve arka plan hizmetini güncellemek üzere L3'e bas.", "Pour vérifier les fichiers, ouvrez Téléchargements et appuyez sur L3 pour mettre à jour le service.", "Per verificare i file, apri Download e premi L3 per aggiornare il servizio.", "A fájlok ellenőrzéséhez nyissa meg a Letöltéseket, és nyomja meg az L3 gombot a BG worker frissítéséhez." },
    { "Download options", "Opções do download", "Opciones de descarga", "İndirme seçenekleri", "Options du téléchargement", "Opzioni del download", "Letöltési beállítások" },
    { "Find and repair damage", "Encontrar e reparar danos", "Buscar y reparar daños", "Hasarı bul ve onar", "Rechercher et réparer les dégâts", "Trova e ripara i danni", "Sérülések keresése és javítása" },
    { "Switch to direct torrent", "Mudar para torrent direto", "Cambiar a torrent directo", "Doğrudan torrente geç", "Passer au torrent direct", "Passa al torrent diretto", "Váltás közvetlen torrentre" },
    { "Switch to {0}", "Mudar para {0}", "Cambiar a {0}", "{0} kullan", "Passer à {0}", "Passa a {0}", "Váltás erre: {0}" },
    { "Changing the download method", "Mudando o método de download", "Cambiando el método de descarga", "İndirme yöntemi değiştiriliyor", "Changement du mode de téléchargement", "Cambio del metodo di download", "A letöltési mód módosítása" },
    { "The download goes on as a direct torrent.", "O download continua como torrent direto.", "La descarga continúa como torrent directo.", "İndirme doğrudan torrent olarak sürüyor.", "Le téléchargement continue en torrent direct.", "Il download prosegue come torrent diretto.", "A letöltés közvetlen torrentként folytatódik." },
    { "The download goes on through the Debrid service.", "O download continua pelo serviço Debrid.", "La descarga continúa a través del servicio Debrid.", "İndirme Debrid hizmeti üzerinden sürüyor.", "Le téléchargement continue via le service Debrid.", "Il download prosegue tramite il servizio Debrid.", "A letöltés a Debrid-szolgáltatáson keresztül folytatódik." },
    { "This download cannot use another method.", "Este download não pode usar outro método.", "Esta descarga no puede usar otro método.", "Bu indirme başka bir yöntem kullanamaz.", "Ce téléchargement ne peut pas utiliser un autre mode.", "Questo download non può usare un altro metodo.", "Ez a letöltés nem használhat másik módszert." },
    { "This download is already finished.", "Este download já terminou.", "Esta descarga ya ha terminado.", "Bu indirme zaten tamamlandı.", "Ce téléchargement est déjà terminé.", "Questo download è già terminato.", "Ez a letöltés már befejeződött." },
    { "Could not save the download method. Check storage and retry.", "Não foi possível salvar o método de download. Verifique o armazenamento e tente de novo.", "No se pudo guardar el método de descarga. Revisa el almacenamiento y reinténtalo.", "İndirme yöntemi kaydedilemedi. Depolamayı kontrol edip tekrar dene.", "Impossible d'enregistrer le mode de téléchargement. Vérifiez le stockage et réessayez.", "Impossibile salvare il metodo di download. Controlla l'archiviazione e riprova.", "A letöltési módot nem sikerült menteni. Ellenőrizze a tárhelyet, és próbálja újra." },
    { "Could not move the files for the other download method. Check the download drive and retry.", "Não foi possível mover os arquivos para o outro método. Verifique a unidade de download e tente de novo.", "No se pudieron mover los archivos para el otro método. Revisa la unidad de descarga y reinténtalo.", "Dosyalar diğer yöntem için taşınamadı. İndirme sürücüsünü kontrol edip tekrar dene.", "Impossible de déplacer les fichiers pour l'autre mode. Vérifiez le disque de téléchargement et réessayez.", "Impossibile spostare i file per l'altro metodo. Controlla l'unità di download e riprova.", "A fájlokat nem sikerült átmozgatni a másik letöltési módhoz. Ellenőrizze a letöltési meghajtót, és próbálja újra." },
    { "Restored the existing download with the chosen method.", "O download existente foi retomado com o método escolhido.", "Se ha recuperado la descarga existente con el método elegido.", "Mevcut indirme seçilen yöntemle geri yüklendi.", "Le téléchargement existant a repris avec le mode choisi.", "Il download esistente è stato ripristinato con il metodo scelto.", "A meglévő letöltés visszaállítva a kiválasztott móddal." },
    { "To change the download method, open Downloads and press L3 to update the BG worker.", "Para mudar o método de download, abra Downloads e pressione L3 para atualizar o serviço.", "Para cambiar el método de descarga, abre Descargas y pulsa L3 para actualizar el servicio.", "İndirme yöntemini değiştirmek için İndirmeler'i aç ve arka plan hizmetini güncellemek üzere L3'e bas.", "Pour changer le mode de téléchargement, ouvrez Téléchargements et appuyez sur L3 pour mettre à jour le service.", "Per cambiare il metodo di download, apri Download e premi L3 per aggiornare il servizio.", "A letöltési mód módosításához nyissa meg a Letöltéseket, és nyomja meg az L3 gombot a BG worker frissítéséhez." },

    // Debrid
    { "Sending the torrent to {0}", "Enviando o torrent ao {0}", "Enviando el torrent a {0}", "Torrent {0} hizmetine gönderiliyor", "Envoi du torrent à {0}", "Invio del torrent a {0}", "Torrent küldése ide: {0}" },
    { "{0} is downloading the torrent: {1}", "{0} está baixando o torrent: {1}", "{0} está descargando el torrent: {1}", "{0} torrent'i indiriyor: {1}", "{0} télécharge le torrent : {1}", "{0} sta scaricando il torrent: {1}", "{0} letölti a torrentet: {1}" },
    { "Downloading from {0} ({1}): {2}", "Baixando do {0} ({1}): {2}", "Descargando de {0} ({1}): {2}", "{0} üzerinden indiriliyor ({1}): {2}", "Téléchargement depuis {0} ({1}) : {2}", "Download da {0} ({1}): {2}", "Letöltés innen: {0} ({1}): {2}" },
    { "Downloaded from {0}", "Baixado do {0}", "Descargado de {0}", "{0} üzerinden indirildi", "Téléchargé depuis {0}", "Scaricato da {0}", "Letöltve innen: {0}" },
    { "{0} refused the API key. Check it in Settings.", "O {0} recusou a chave de API. Confira em Configurações.", "{0} rechazó la clave API. Revísala en Ajustes.", "{0} API anahtarını reddetti. Ayarlar'dan kontrol et.", "{0} a refusé la clé API. Vérifiez-la dans Paramètres.", "{0} ha rifiutato la chiave API. Controllala in Impostazioni.", "{0} elutasította az API-kulcsot. Ellenőrizd a Beállításokban." },
    { "Could not reach {0}. Check the internet connection.", "Não foi possível acessar o {0}. Verifique a internet.", "No se pudo conectar con {0}. Revisa la conexión.", "{0} hizmetine ulaşılamadı. İnternet bağlantısını kontrol et.", "Impossible de joindre {0}. Vérifiez la connexion.", "Impossibile raggiungere {0}. Controlla la connessione.", "{0} nem érhető el. Ellenőrizd az internetkapcsolatot." },
    { "The download from {0} was interrupted ({1}); retrying.", "O download do {0} foi interrompido ({1}); tentando de novo.", "La descarga de {0} se interrumpió ({1}); reintentando.", "{0} indirmesi kesildi ({1}); yeniden deneniyor.", "Le téléchargement depuis {0} a été interrompu ({1}) ; nouvelle tentative.", "Il download da {0} si è interrotto ({1}); nuovo tentativo.", "A letöltés innen megszakadt: {0} ({1}); újrapróbálás." },
    { "{0} sent a file larger than it listed: {1}.", "O {0} enviou um arquivo maior que o informado: {1}.", "{0} envió un archivo más grande que el indicado: {1}.", "{0} belirttiğinden büyük bir dosya gönderdi: {1}.", "{0} a envoyé un fichier plus grand qu'annoncé : {1}.", "{0} ha inviato un file più grande di quello indicato: {1}.", "{0} a megadottnál nagyobb fájlt küldött: {1}." },
    { "{0} lost the transfer.", "O {0} perdeu a transferência.", "{0} perdió la transferencia.", "{0} aktarımı kaybetti.", "{0} a perdu le transfert.", "{0} ha perso il trasferimento.", "{0} elvesztette az átvitelt." },
    { "{0} could not download this torrent ({1}).", "O {0} não conseguiu baixar este torrent ({1}).", "{0} no pudo descargar este torrent ({1}).", "{0} bu torrent'i indiremedi ({1}).", "{0} n'a pas pu télécharger ce torrent ({1}).", "{0} non è riuscito a scaricare questo torrent ({1}).", "{0} nem tudta letölteni ezt a torrentet ({1})." },
    { "{0} could not download this torrent.", "O {0} não conseguiu baixar este torrent.", "{0} no pudo descargar este torrent.", "{0} bu torrent'i indiremedi.", "{0} n'a pas pu télécharger ce torrent.", "{0} non è riuscito a scaricare questo torrent.", "{0} nem tudta letölteni ezt a torrentet." },
    { "Debrid is not set up. Choose a service and its API key in Settings.", "O Debrid não está configurado. Escolha o serviço e a chave em Configurações.", "Debrid no está configurado. Elige el servicio y su clave en Ajustes.", "Debrid ayarlanmadı. Ayarlar'dan hizmeti ve anahtarını seç.", "Debrid n'est pas configuré. Choisissez le service et sa clé dans Paramètres.", "Debrid non è configurato. Scegli il servizio e la chiave in Impostazioni.", "A Debrid nincs beállítva. Válassz szolgáltatást és API-kulcsot a Beállításokban." },
    { "Check for updates", "Procurar atualizações", "Buscar actualizaciones", "Güncellemeleri denetle", "Rechercher des mises à jour", "Cerca aggiornamenti", "Frissítések keresése" },
    { "Not checked", "Não verificado", "Sin comprobar", "Denetlenmedi", "Non vérifié", "Non verificato", "Nincs ellenőrizve" },
    { "Check now", "Verificar agora", "Comprobar ahora", "Şimdi denetle", "Vérifier", "Verifica ora", "Ellenőrzés most" },
    { "Install update", "Instalar atualização", "Instalar actualización", "Güncellemeyi yükle", "Installer la mise à jour", "Installa aggiornamento", "Frissítés telepítése" },
    { "Close NULL_store", "Fechar o NULL_store", "Cerrar NULL_store", "NULL_store'u kapat", "Fermer NULL_store", "Chiudi NULL_store", "NULL_store bezárása" },
    { "The update is saved at {0}. Close NULL_store, then install it with Settings > Debug Settings > Game > Package Installer.", "A atualização foi salva em {0}. Feche o NULL_store e instale-a com Settings > Debug Settings > Game > Package Installer.", "La actualización se guardó en {0}. Cierra NULL_store e instálala con Settings > Debug Settings > Game > Package Installer.", "Güncelleme {0} konumuna kaydedildi. NULL_store'u kapatıp Settings > Debug Settings > Game > Package Installer ile yükleyin.", "La mise à jour est enregistrée dans {0}. Fermez NULL_store, puis installez-la avec Settings > Debug Settings > Game > Package Installer.", "L'aggiornamento è salvato in {0}. Chiudi NULL_store, poi installalo con Settings > Debug Settings > Game > Package Installer.", "A frissítés ide van mentve: {0}. Zárd be a NULL_store-t, majd telepítsd a Settings > Debug Settings > Game > Package Installer menüvel." },
    { "Checking…", "Verificando…", "Comprobando…", "Denetleniyor…", "Vérification…", "Verifica…", "Ellenőrzés…" },
    { "No release found, or GitHub is unreachable.", "Nenhuma versão encontrada ou GitHub inacessível.", "No se encontró ninguna versión o GitHub no responde.", "Sürüm bulunamadı veya GitHub'a ulaşılamıyor.", "Aucune version trouvée, ou GitHub est injoignable.", "Nessuna versione trovata o GitHub non raggiungibile.", "Nincs kiadás, vagy a GitHub nem érhető el." },
    { "Up to date  \xC2\xB7  build {0}", "Atualizado  \xC2\xB7  build {0}", "Actualizado  \xC2\xB7  build {0}", "Güncel  \xC2\xB7  sürüm {0}", "À jour  \xC2\xB7  build {0}", "Aggiornato  \xC2\xB7  build {0}", "Naprakész  \xC2\xB7  {0}. build" },
    { "New build {0} available", "Nova build {0} disponível", "Nueva build {0} disponible", "Yeni sürüm {0} mevcut", "Nouvelle build {0} disponible", "Nuova build {0} disponibile", "Új, {0}. build érhető el" },
    { "Downloading build {0}  \xC2\xB7  {1}%", "Baixando build {0}  \xC2\xB7  {1}%", "Descargando build {0}  \xC2\xB7  {1}%", "Sürüm {0} indiriliyor  \xC2\xB7  %{1}", "Téléchargement de la build {0}  \xC2\xB7  {1} %", "Download della build {0}  \xC2\xB7  {1}%", "{0}. build letöltése  \xC2\xB7  {1}%" },
    { "The update download stopped. Retry.", "O download da atualização parou. Tente novamente.", "La descarga de la actualización se detuvo. Reintenta.", "Güncelleme indirmesi durdu. Yeniden dene.", "Le téléchargement de la mise à jour s'est arrêté. Réessayez.", "Il download dell'aggiornamento si è interrotto. Riprova.", "A frissítés letöltése megállt. Próbáld újra." },
    { "The update failed its SHA-256 check. Retry.", "A atualização falhou na verificação SHA-256. Tente novamente.", "La actualización no superó la comprobación SHA-256. Reintenta.", "Güncelleme SHA-256 denetimini geçemedi. Yeniden dene.", "La mise à jour a échoué au contrôle SHA-256. Réessayez.", "L'aggiornamento non ha superato il controllo SHA-256. Riprova.", "A frissítés megbukott az SHA-256 ellenőrzésen. Próbáld újra." },
    { "Could not save the update. Check internal storage.", "Não foi possível salvar a atualização. Verifique o armazenamento interno.", "No se pudo guardar la actualización. Revisa el almacenamiento interno.", "Güncelleme kaydedilemedi. Dahili depolamayı kontrol et.", "Impossible d'enregistrer la mise à jour. Vérifiez le stockage interne.", "Impossibile salvare l'aggiornamento. Controlla la memoria interna.", "A frissítés mentése nem sikerült. Ellenőrizd a belső tárhelyet." },
    { "The release is not a NULL_store package.", "A versão publicada não é um pacote do NULL_store.", "La versión publicada no es un paquete de NULL_store.", "Yayınlanan sürüm bir NULL_store paketi değil.", "La version publiée n'est pas un paquet NULL_store.", "La versione pubblicata non è un pacchetto NULL_store.", "A kiadás nem NULL_store csomag." },
    { "Build {0} saved  \xC2\xB7  install it with Package Installer", "Build {0} salva  \xC2\xB7  instale com o Package Installer", "Build {0} guardada  \xC2\xB7  instálala con Package Installer", "Sürüm {0} kaydedildi  \xC2\xB7  Package Installer ile yükle", "Build {0} enregistrée  \xC2\xB7  installez-la avec Package Installer", "Build {0} salvata  \xC2\xB7  installala con Package Installer", "{0}. build mentve  \xC2\xB7  telepítsd a Package Installerrel" },
    { "NULL_store build {0} is available. Open Settings to install it.", "NULL_store build {0} disponível. Abra as Configurações para instalar.", "NULL_store build {0} disponible. Abre Ajustes para instalarla.", "NULL_store sürüm {0} mevcut. Yüklemek için Ayarlar'ı aç.", "NULL_store build {0} disponible. Ouvrez les Paramètres pour l'installer.", "NULL_store build {0} disponibile. Apri le Impostazioni per installarla.", "Elérhető a NULL_store {0}. buildje. A telepítéshez nyisd meg a Beállításokat." },
    { "NULL_store build {0} is saved as /data/pkg/NULL_store-update.pkg. Close the store and install it with the GoldHEN Package Installer.", "O NULL_store build {0} foi salvo em /data/pkg/NULL_store-update.pkg. Feche a loja e instale-o com o GoldHEN Package Installer.", "NULL_store build {0} se guardó en /data/pkg/NULL_store-update.pkg. Cierra la tienda e instálalo con GoldHEN Package Installer.", "NULL_store sürüm {0}, /data/pkg/NULL_store-update.pkg olarak kaydedildi. Mağazayı kapat ve GoldHEN Package Installer ile yükle.", "NULL_store build {0} est enregistré dans /data/pkg/NULL_store-update.pkg. Fermez la boutique et installez-le avec GoldHEN Package Installer.", "NULL_store build {0} è salvato in /data/pkg/NULL_store-update.pkg. Chiudi lo store e installalo con GoldHEN Package Installer.", "A NULL_store {0}. buildje ide került: /data/pkg/NULL_store-update.pkg. Zárd be a store-t, és telepítsd a GoldHEN Package Installerrel." },
    { "The newest release has no build number.", "A versão mais recente não tem número de build.", "La versión más reciente no tiene número de build.", "En yeni sürümün build numarası yok.", "La dernière version n'a pas de numéro de build.", "L'ultima versione non ha un numero di build.", "A legfrissebb kiadásban nincs build-szám." },
    { "The newest release has no verifiable package.", "A versão mais recente não tem um pacote verificável.", "La versión más reciente no tiene un paquete verificable.", "En yeni sürümde doğrulanabilir bir paket yok.", "La dernière version n'a pas de paquet vérifiable.", "L'ultima versione non ha un pacchetto verificabile.", "A legfrissebb kiadásban nincs ellenőrizhető csomag." },
    { "The newest release has no SHA256SUMS.txt.", "A versão mais recente não tem o SHA256SUMS.txt.", "La versión más reciente no tiene SHA256SUMS.txt.", "En yeni sürümde SHA256SUMS.txt yok.", "La dernière version n'a pas de fichier SHA256SUMS.txt.", "L'ultima versione non ha il file SHA256SUMS.txt.", "A legfrissebb kiadásban nincs SHA256SUMS.txt fájl." },
    { "The release has no checksum for its package. Retry later.", "A versão não tem soma de verificação para o seu pacote. Tente mais tarde.", "La versión no tiene suma de comprobación para su paquete. Reintente más tarde.", "Sürümde paketin denetim toplamı yok. Daha sonra yeniden deneyin.", "La version n'a pas de somme de contrôle pour son paquet. Réessayez plus tard.", "La versione non ha una somma di controllo per il suo pacchetto. Riprova più tardi.", "A kiadásban nincs ellenőrző összeg a csomaghoz. Próbálja újra később." },
    { "The update feed sent an unreadable answer.", "O feed de atualização enviou uma resposta ilegível.", "El canal de actualizaciones envió una respuesta ilegible.", "Güncelleme kaynağı okunamayan bir yanıt gönderdi.", "Le flux de mises à jour a envoyé une réponse illisible.", "Il feed degli aggiornamenti ha inviato una risposta illeggibile.", "A frissítési forrás olvashatatlan választ küldött." },
    { "Could not start the update check.", "Não foi possível iniciar a verificação de atualização.", "No se pudo iniciar la comprobación de actualizaciones.", "Güncelleme denetimi başlatılamadı.", "Impossible de lancer la vérification des mises à jour.", "Impossibile avviare la verifica degli aggiornamenti.", "A frissítés-ellenőrzést nem sikerült elindítani." },
};
// clang-format on

Language gLanguage = Language::English;

const char* column(const Row& row, Language language)
{
    switch (language) {
    case Language::Portuguese: return row.pt;
    case Language::Spanish: return row.es;
    case Language::Turkish: return row.tr;
    case Language::French: return row.fr;
    case Language::Italian: return row.it;
    case Language::Hungarian: return row.hu;
    default: return row.en;
    }
}

const std::unordered_map<std::string, const Row*>& rows()
{
    static const std::unordered_map<std::string, const Row*> map = [] {
        std::unordered_map<std::string, const Row*> m;
        for (const Row& row : kRows) {
            m.emplace(row.en, &row);
        }
        return m;
    }();
    return map;
}

std::string fill(std::string text, const std::string* parts, int count)
{
    for (int i = 0; i < count; i++) {
        const std::string mark = "{" + std::to_string(i) + "}";
        for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + parts[i].size())) {
            text.replace(at, mark.size(), parts[i]);
        }
    }
    return text;
}

// Matches `text` against a pattern with {n} marks; fills `parts`.
bool match(const std::string& pattern, const std::string& text, std::string parts[3])
{
    size_t p = 0, t = 0;
    while (p < pattern.size()) {
        const size_t mark = pattern.find('{', p);
        const std::string literal = pattern.substr(p, mark == std::string::npos ? std::string::npos : mark - p);
        if (text.compare(t, literal.size(), literal) != 0) return false;
        t += literal.size();
        if (mark == std::string::npos) return t == text.size();
        const int index = pattern[mark + 1] - '0';
        if (index < 0 || index > 2 || mark + 2 >= pattern.size() || pattern[mark + 2] != '}') return false;
        p = mark + 3;
        // The part ends where the next literal starts (its last occurrence when
        // nothing follows it, so the end of the text closes the pattern).
        const size_t next = pattern.find('{', p);
        const std::string after = pattern.substr(p, next == std::string::npos ? std::string::npos : next - p);
        size_t end;
        if (after.empty()) {
            if (next != std::string::npos) return false; // two marks in a row
            end = text.size();
        } else if (next == std::string::npos) {
            if (text.size() < after.size() || text.compare(text.size() - after.size(), after.size(), after) != 0) return false;
            end = text.size() - after.size();
        } else {
            end = text.find(after, t);
        }
        if (end == std::string::npos || end < t) return false;
        parts[index] = text.substr(t, end - t);
        t = end;
    }
    return t == text.size();
}

} // namespace

void setLanguage(Language language)
{
    gLanguage = language;
}

Language currentLanguage()
{
    return gLanguage;
}

Language languageFromConsole(int code)
{
    switch (code) {
    case 7:  // Portuguese (Portugal)
    case 17: // Portuguese (Brazil)
        return Language::Portuguese;
    case 3:  // Spanish
    case 20: // Spanish (Latin America)
        return Language::Spanish;
    case 19: return Language::Turkish;
    case 24: return Language::Hungarian;
    case 2:  // French
    case 22: // French (Canada)
        return Language::French;
    case 5: return Language::Italian;
    default: return Language::English;
    }
}

Language languageFromName(const std::string& name)
{
    if (name == "pt") return Language::Portuguese;
    if (name == "es") return Language::Spanish;
    if (name == "tr") return Language::Turkish;
    if (name == "fr") return Language::French;
    if (name == "it") return Language::Italian;
    if (name == "hu") return Language::Hungarian;
    return Language::English;
}

const char* tr(const char* english)
{
    if (gLanguage == Language::English || !english) return english;
    const auto found = rows().find(english);
    return found == rows().end() ? english : column(*found->second, gLanguage);
}

std::string tr(const std::string& english)
{
    if (gLanguage == Language::English) return english;
    const auto found = rows().find(english);
    return found == rows().end() ? english : std::string(column(*found->second, gLanguage));
}

std::string trf(const char* english, const std::string& a, const std::string& b, const std::string& c)
{
    const std::string parts[3] = { a, b, c };
    return fill(tr(english), parts, 3);
}

std::string trMessage(const std::string& english)
{
    if (gLanguage == Language::English || english.empty()) return english;
    const auto found = rows().find(english);
    if (found != rows().end()) return column(*found->second, gLanguage);
    for (const Row& row : kRows) {
        if (!strchr(row.en, '{')) continue;
        std::string parts[3];
        if (match(row.en, english, parts)) {
            // A part may itself be a known text ("3 updated / ..." inside a notice).
            for (std::string& part : parts) part = trMessage(part);
            return fill(column(row, gLanguage), parts, 3);
        }
    }
    return english;
}

} // namespace ns
