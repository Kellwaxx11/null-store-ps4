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

    // Install
    { "Install downloaded packages", "Instalar pacotes baixados", "Instalar paquetes descargados", "İndirilen paketleri yükle", "Installer les paquets téléchargés", "Installa i pacchetti scaricati", "Letöltött csomagok telepítése" },
    { "Extract archives", "Extrair arquivos", "Extraer archivos", "Arşivleri çıkar", "Extraire les archives", "Estrai gli archivi", "Archívumok kibontása" },
    { "Archives in this download", "Arquivos deste download", "Archivos de esta descarga", "Bu indirmedeki arşivler", "Archives de ce téléchargement", "Archivi di questo download", "A letöltés archívumai" },
    { "No complete .pkg files found. Extract an archive to find packages.", "Nenhum arquivo .pkg completo. Extraia um arquivo compactado para encontrar pacotes.", "No se encontraron archivos .pkg completos. Extrae un archivo para encontrar paquetes.", "Tamamlanmış .pkg bulunamadı. Paketleri görmek için bir arşivi çıkarın.", "Aucun fichier .pkg complet. Extrayez une archive pour trouver des paquets.", "Nessun file .pkg completo. Estrai un archivio per trovare i pacchetti.", "Nincs kész .pkg fájl. Bontsd ki az archívumot a csomagok megkereséséhez." },
    { "Checking downloaded PKG files...", "Verificando arquivos PKG baixados...", "Comprobando archivos PKG descargados...", "İndirilen PKG dosyaları denetleniyor...", "Vérification des fichiers PKG téléchargés...", "Verifica dei file PKG scaricati...", "Letöltött PKG fájlok ellenőrzése..." },
    { "Choose a package. Install the base game before updates or DLC.", "Escolha um pacote. Instale o jogo base antes de atualizações ou DLC.", "Elige un paquete. Instala el juego base antes de actualizaciones o DLC.", "Bir paket seç. Güncelleme veya DLC'den önce ana oyunu yükle.", "Choisissez un paquet. Installez le jeu de base avant les mises à jour ou DLC.", "Scegli un pacchetto. Installa il gioco base prima di aggiornamenti o DLC.", "Válassz csomagot. Az alapjátékot telepítsd a frissítések és a DLC előtt." },
    { "Install selected package", "Instalar pacote selecionado", "Instalar paquete seleccionado", "Seçili paketi yükle", "Installer le paquet choisi", "Installa il pacchetto scelto", "Kiválasztott csomag telepítése" },
    { "Installed", "Instalado", "Instalado", "Yüklendi", "Installé", "Installato", "Telepítve" },
    { "Installing", "Instalando", "Instalando", "Yükleniyor", "Installation", "Installazione", "Telepítés" },
    { "Ready to install", "Pronto para instalar", "Listo para instalar", "Yüklemeye hazır", "Prêt à installer", "Pronto da installare", "Telepítésre kész" },
    { "Preparing system installation", "Preparando a instalação no sistema", "Preparando la instalación en el sistema", "Sistem yüklemesi hazırlanıyor", "Préparation de l'installation", "Preparazione dell'installazione", "Rendszertelepítés előkészítése" },
    { "Registered with PS4 installer", "Registrado no instalador do PS4", "Registrado en el instalador de PS4", "PS4 yükleyicisine kaydedildi", "Enregistré auprès de l'installateur PS4", "Registrato nel programma di installazione PS4", "Átadva a PS4 telepítőjének" },
    { "Update package; base game required", "Pacote de atualização; requer o jogo base", "Paquete de actualización; requiere el juego base", "Güncelleme paketi; ana oyun gerekli", "Paquet de mise à jour ; jeu de base requis", "Pacchetto di aggiornamento; serve il gioco base", "Frissítőcsomag; alapjáték szükséges" },
    { "No complete .pkg files found. Archives must be extracted first.", "Nenhum arquivo .pkg completo encontrado. Arquivos compactados precisam ser extraídos antes.", "No se encontraron archivos .pkg completos. Primero hay que extraer los archivos comprimidos.", "Tam .pkg dosyası bulunamadı. Arşivler önce çıkarılmalı.", "Aucun fichier .pkg complet trouvé. Les archives doivent d'abord être extraites.", "Nessun file .pkg completo trovato. Gli archivi vanno prima estratti.", "Nincs teljes .pkg fájl. Az archívumokat előbb ki kell csomagolni." },
    { "No complete .pkg files found.", "Nenhum arquivo .pkg completo encontrado.", "No se encontraron archivos .pkg completos.", "Tam .pkg dosyası bulunamadı.", "Aucun fichier .pkg complet trouvé.", "Nessun file .pkg completo trovato.", "Nincs kész .pkg fájl." },
    { "Install all: {0} of {1}", "Instalar tudo: {0} de {1}", "Instalar todo: {0} de {1}", "Tümünü yükle: {0}/{1}", "Tout installer : {0} sur {1}", "Installa tutto: {0} di {1}", "Összes telepítése: {0} / {1}" },
    { "Install paused at {0} of {1}", "Instalação pausada em {0} de {1}", "Instalación pausada en {0} de {1}", "Yükleme {0}/{1} konumunda duraklatıldı", "Installation en pause à {0} sur {1}", "Installazione in pausa a {0} di {1}", "A telepítés szüneteltetve: {0} / {1}" },
    { "Continue with next package", "Continuar com o próximo pacote", "Continuar con el siguiente paquete", "Sonraki paketle devam et", "Continuer avec le paquet suivant", "Continua con il prossimo pacchetto", "Folytatás a következő csomaggal" },
    { "Install all", "Instalar tudo", "Instalar todo", "Tümünü yükle", "Tout installer", "Installa tutto", "Összes telepítése" },
    { "Cancel remaining", "Cancelar os restantes", "Cancelar los restantes", "Kalanları iptal et", "Annuler les suivants", "Annulla i rimanenti", "A többi megszakítása" },
    { "Install selected package", "Instalar pacote selecionado", "Instalar paquete seleccionado", "Seçili paketi yükle", "Installer le paquet sélectionné", "Installa il pacchetto selezionato", "Kiválasztott csomag telepítése" },
    { "Extracting {0}/{1}", "Extraindo {0}/{1}", "Extrayendo {0}/{1}", "{0}/{1} çıkarılıyor", "Extraction {0}/{1}", "Estrazione {0}/{1}", "Kibontás: {0}/{1}" },
    { "Extraction paused {0}/{1}", "Extração pausada {0}/{1}", "Extracción pausada {0}/{1}", "Çıkarma duraklatıldı {0}/{1}", "Extraction en pause {0}/{1}", "Estrazione in pausa {0}/{1}", "A kibontás szüneteltetve: {0}/{1}" },
    { "Extracting {0}% ({1}/{2} files)", "Extraindo {0}% ({1}/{2} arquivos)", "Extrayendo {0}% ({1}/{2} archivos)", "{0}% çıkarılıyor ({1}/{2} dosya)", "Extraction {0} % ({1}/{2} fichiers)", "Estrazione {0}% ({1}/{2} file)", "Kibontás: {0}% ({1}/{2} fájl)" },
    { "Extraction paused {0}% ({1}/{2} files)", "Extração pausada {0}% ({1}/{2} arquivos)", "Extracción pausada {0}% ({1}/{2} archivos)", "Çıkarma duraklatıldı {0}% ({1}/{2} dosya)", "Extraction en pause {0} % ({1}/{2} fichiers)", "Estrazione in pausa {0}% ({1}/{2} file)", "A kibontás szüneteltetve: {0}% ({1}/{2} fájl)" },
    { "Archives extracted", "Arquivos extraídos", "Archivos extraídos", "Arşivler çıkarıldı", "Archives extraites", "Archivi estratti", "Archívumok kibontva" },
    { "Extraction cancelled", "Extração cancelada", "Extracción cancelada", "Çıkarma iptal edildi", "Extraction annulée", "Estrazione annullata", "A kibontás megszakítva" },
    { "Pause extraction", "Pausar extração", "Pausar extracción", "Çıkarmayı duraklat", "Mettre l’extraction en pause", "Pausa estrazione", "Kibontás szüneteltetése" },
    { "Resume extraction", "Retomar extração", "Reanudar extracción", "Çıkarmaya devam et", "Reprendre l’extraction", "Riprendi estrazione", "Kibontás folytatása" },
    { "Cancel extraction", "Cancelar extração", "Cancelar extracción", "Çıkarmayı iptal et", "Annuler l’extraction", "Annulla estrazione", "Kibontás megszakítása" },

    // Settings
    { "Catalog source", "Fonte do catálogo", "Fuente del catálogo", "Katalog kaynağı", "Source du catalogue", "Fonte del catalogo", "Katalógus forrása" },
    { "Sort games by", "Ordenar jogos por", "Ordenar juegos por", "Oyunları sırala", "Trier les jeux par", "Ordina i giochi per", "Játékok rendezése" },
    { "Download location", "Local de download", "Ubicación de descarga", "İndirme konumu", "Emplacement de téléchargement", "Posizione dei download", "Letöltési hely" },
    { "Debrid service", "Serviço Debrid", "Servicio Debrid", "Debrid hizmeti", "Service Debrid", "Servizio Debrid", "Debrid szolgáltatás" },
    { "Debrid API key", "Chave de API do Debrid", "Clave API de Debrid", "Debrid API anahtarı", "Clé API Debrid", "Chiave API Debrid", "Debrid API-kulcs" },
    { "Download Settings", "Configurações de download", "Ajustes de descarga", "İndirme ayarları", "Paramètres de téléchargement", "Impostazioni di download", "Letöltési beállítások" },
    { "Torrent Client", "Cliente torrent", "Cliente torrent", "Torrent istemcisi", "Client torrent", "Client torrent", "Torrent-kliens" },
    { "Direct Downloads", "Downloads diretos", "Descargas directas", "Doğrudan indirmeler", "Téléchargements directs", "Download diretti", "Közvetlen letöltések" },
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
    { "Extract archives", "Extrair arquivos compactados", "Extraer archivos comprimidos", "Arşivleri çıkar", "Extraire les archives", "Estrai gli archivi", "Archívumok kibontása" },
    { "Extract", "Extrair", "Extraer", "Çıkar", "Extraire", "Estrai", "Kibontás" },
    { "Extract and delete the archive", "Extrair e excluir o arquivo compactado", "Extraer y eliminar el archivo comprimido", "Arşivi çıkar ve sil", "Extraire et supprimer l’archive", "Estrai ed elimina l’archivio", "Kibontás és az archívum törlése" },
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
    { "Official artwork", "Arte oficial", "Arte oficial", "Resmi görseller", "Visuels officiels", "Grafica ufficiale", "Hivatalos borítók" },
    { "Refresh catalogue", "Atualizar catálogo", "Actualizar catálogo", "Kataloğu yenile", "Actualiser le catalogue", "Aggiorna catalogo", "Katalógus frissítése" },
    { "RuTracker cookies need updating. Open the bridge page on your PC or phone.", "Os cookies do RuTracker precisam ser atualizados. Abra a página da ponte no PC ou celular.", "Hay que actualizar las cookies de RuTracker. Abre la página del puente en tu PC o teléfono.", "RuTracker çerezlerinin güncellenmesi gerekiyor. Köprü sayfasını PC'nizde veya telefonunuzda açın.", "Les cookies RuTracker doivent être mis à jour. Ouvrez la page du pont sur votre PC ou votre téléphone.", "I cookie RuTracker devono essere aggiornati. Apri la pagina del bridge sul PC o sul telefono.", "A RuTracker-sütiket frissíteni kell. Nyisd meg a hídoldalt a számítógépeden vagy a telefonodon." },
    { "Choose a service first", "Escolha um serviço primeiro", "Elige primero un servicio", "Önce bir hizmet seç", "Choisissez d'abord un service", "Scegli prima un servizio", "Előbb válassz szolgáltatást" },
    { "Not set", "Não definida", "Sin definir", "Ayarlanmadı", "Non définie", "Non impostata", "Nincs megadva" },
    { "Saved", "Salva", "Guardada", "Kaydedildi", "Enregistrée", "Salvata", "Mentve" },
    { "On  \xC2\xB7  official icons", "Ligado  \xC2\xB7  ícones oficiais", "Activado  \xC2\xB7  iconos oficiales", "Açık  \xC2\xB7  resmi simgeler", "Activé  \xC2\xB7  icônes officielles", "Attivo  \xC2\xB7  icone ufficiali", "Be  \xC2\xB7  hivatalos ikonok" },
    { "Off  \xC2\xB7  source covers", "Desligado  \xC2\xB7  capas das fontes", "Desactivado  \xC2\xB7  portadas de las fuentes", "Kapalı  \xC2\xB7  kaynak kapakları", "Désactivé  \xC2\xB7  jaquettes des sources", "Disattivo  \xC2\xB7  copertine delle fonti", "Ki  \xC2\xB7  forrás borítói" },
    { "Change", "Alterar", "Cambiar", "Değiştir", "Modifier", "Modifica", "Módosítás" },
    { "Close", "Fechar", "Cerrar", "Kapat", "Fermer", "Chiudi", "Bezárás" },
    { "Refresh now", "Atualizar agora", "Actualizar ahora", "Şimdi yenile", "Actualiser", "Aggiorna ora", "Frissítés most" },
    { "Check for updates", "Procurar atualizações", "Buscar actualizaciones", "Güncellemeleri denetle", "Rechercher des mises à jour", "Cerca aggiornamenti", "Frissítések keresése" },
    { "Not checked", "Não verificado", "Sin comprobar", "Denetlenmedi", "Non vérifié", "Non verificato", "Nincs ellenőrizve" },
    { "Check now", "Verificar agora", "Comprobar ahora", "Şimdi denetle", "Vérifier", "Verifica ora", "Ellenőrzés most" },
    { "Install update", "Instalar atualização", "Instalar actualización", "Güncellemeyi yükle", "Installer la mise à jour", "Installa aggiornamento", "Frissítés telepítése" },
    { "Close NULL_store", "Fechar o NULL_store", "Cerrar NULL_store", "NULL_store'u kapat", "Fermer NULL_store", "Chiudi NULL_store", "NULL_store bezárása" },
    { "Open PS4 Settings", "Abrir as Configurações do PS4", "Abrir la configuración de PS4", "PS4 Ayarlarını aç", "Ouvrir les réglages de la PS4", "Apri le Impostazioni della PS4", "PS4 beállításainak megnyitása" },
    { "The update is saved at {0}. Close NULL_store, then install it with Settings > Debug Settings > Game > Package Installer.", "A atualização foi salva em {0}. Feche o NULL_store e instale-a com Settings > Debug Settings > Game > Package Installer.", "La actualización se guardó en {0}. Cierra NULL_store e instálala con Settings > Debug Settings > Game > Package Installer.", "Güncelleme {0} konumuna kaydedildi. NULL_store'u kapatıp Settings > Debug Settings > Game > Package Installer ile yükleyin.", "La mise à jour est enregistrée dans {0}. Fermez NULL_store, puis installez-la avec Settings > Debug Settings > Game > Package Installer.", "L'aggiornamento è salvato in {0}. Chiudi NULL_store, poi installalo con Settings > Debug Settings > Game > Package Installer.", "A frissítés ide van mentve: {0}. Zárd be a NULL_store-t, majd telepítsd a Settings > Debug Settings > Game > Package Installer menüvel." },
    { "Could not open Settings ({0}). Open it yourself: Settings > Debug Settings > Game > Package Installer.", "Não foi possível abrir as Configurações ({0}). Abra-as manualmente: Settings > Debug Settings > Game > Package Installer.", "No se pudo abrir la configuración ({0}). Ábrela tú: Settings > Debug Settings > Game > Package Installer.", "Ayarlar açılamadı ({0}). Kendiniz açın: Settings > Debug Settings > Game > Package Installer.", "Impossible d'ouvrir les réglages ({0}). Ouvrez-les vous-même : Settings > Debug Settings > Game > Package Installer.", "Impossibile aprire le Impostazioni ({0}). Aprile tu: Settings > Debug Settings > Game > Package Installer.", "A beállítások nem nyithatók meg ({0}). Nyisd meg kézzel: Settings > Debug Settings > Game > Package Installer." },
    { "Could not open Settings. Open it yourself: Settings > Debug Settings > Game > Package Installer.", "Não foi possível abrir as Configurações. Abra-as manualmente: Settings > Debug Settings > Game > Package Installer.", "No se pudo abrir la configuración. Ábrela tú: Settings > Debug Settings > Game > Package Installer.", "Ayarlar açılamadı. Kendiniz açın: Settings > Debug Settings > Game > Package Installer.", "Impossible d'ouvrir les réglages. Ouvrez-les vous-même : Settings > Debug Settings > Game > Package Installer.", "Impossibile aprire le Impostazioni. Aprile tu: Settings > Debug Settings > Game > Package Installer.", "A beállítások nem nyithatók meg. Nyisd meg kézzel: Settings > Debug Settings > Game > Package Installer." },
    { "Settings was already opened once in this run. Open it yourself: Settings > Debug Settings > Game > Package Installer.", "As Configurações já foram abertas uma vez nesta sessão. Abra-as manualmente: Settings > Debug Settings > Game > Package Installer.", "La configuración ya se abrió una vez en esta sesión. Ábrela tú: Settings > Debug Settings > Game > Package Installer.", "Ayarlar bu oturumda zaten bir kez açıldı. Kendiniz açın: Settings > Debug Settings > Game > Package Installer.", "Les réglages ont déjà été ouverts une fois pendant cette session. Ouvrez-les vous-même : Settings > Debug Settings > Game > Package Installer.", "Le Impostazioni sono già state aperte una volta in questa sessione. Aprile tu: Settings > Debug Settings > Game > Package Installer.", "A beállításokat ebben a munkamenetben már egyszer megnyitottuk. Nyisd meg kézzel: Settings > Debug Settings > Game > Package Installer." },
    { "Language", "Idioma", "Idioma", "Dil", "Langue", "Lingua", "Nyelv" },
    { "Automatic", "Automático", "Automático", "Otomatik", "Automatique", "Automatico", "Automatikus" },
    { "Checking…", "Verificando…", "Comprobando…", "Denetleniyor…", "Vérification…", "Verifica…", "Ellenőrzés…" },
    { "No release found, or GitHub is unreachable.", "Nenhuma versão encontrada ou GitHub inacessível.", "No se encontró ninguna versión o GitHub no responde.", "Sürüm bulunamadı veya GitHub'a ulaşılamıyor.", "Aucune version trouvée, ou GitHub est injoignable.", "Nessuna versione trovata o GitHub non raggiungibile.", "Nincs kiadás, vagy a GitHub nem érhető el." },
    { "Up to date  \xC2\xB7  build {0}", "Atualizado  \xC2\xB7  build {0}", "Actualizado  \xC2\xB7  build {0}", "Güncel  \xC2\xB7  sürüm {0}", "À jour  \xC2\xB7  build {0}", "Aggiornato  \xC2\xB7  build {0}", "Naprakész  \xC2\xB7  {0}. build" },
    { "New build {0} available", "Nova build {0} disponível", "Nueva build {0} disponible", "Yeni sürüm {0} mevcut", "Nouvelle build {0} disponible", "Nuova build {0} disponibile", "Új, {0}. build érhető el" },
    { "Downloading build {0}  \xC2\xB7  {1}%", "Baixando build {0}  \xC2\xB7  {1}%", "Descargando build {0}  \xC2\xB7  {1}%", "Sürüm {0} indiriliyor  \xC2\xB7  %{1}", "Téléchargement de la build {0}  \xC2\xB7  {1} %", "Download della build {0}  \xC2\xB7  {1}%", "{0}. build letöltése  \xC2\xB7  {1}%" },
    { "The update download stopped. Retry.", "O download da atualização parou. Tente novamente.", "La descarga de la actualización se detuvo. Reintenta.", "Güncelleme indirmesi durdu. Yeniden dene.", "Le téléchargement de la mise à jour s'est arrêté. Réessayez.", "Il download dell'aggiornamento si è interrotto. Riprova.", "A frissítés letöltése megállt. Próbáld újra." },
    { "The update failed its SHA-256 check. Retry.", "A atualização falhou na verificação SHA-256. Tente novamente.", "La actualización no superó la comprobación SHA-256. Reintenta.", "Güncelleme SHA-256 denetimini geçemedi. Yeniden dene.", "La mise à jour a échoué au contrôle SHA-256. Réessayez.", "L'aggiornamento non ha superato il controllo SHA-256. Riprova.", "A frissítés megbukott az SHA-256 ellenőrzésen. Próbáld újra." },
    { "Could not save the update. Check internal storage.", "Não foi possível salvar a atualização. Verifique o armazenamento interno.", "No se pudo guardar la actualización. Revisa el almacenamiento interno.", "Güncelleme kaydedilemedi. Dahili depolamayı kontrol et.", "Impossible d'enregistrer la mise à jour. Vérifiez le stockage interne.", "Impossibile salvare l'aggiornamento. Controlla la memoria interna.", "A frissítés mentése nem sikerült. Ellenőrizd a belső tárhelyet." },
    { "The release is not a NULL_store package.", "A versão publicada não é um pacote do NULL_store.", "La versión publicada no es un paquete de NULL_store.", "Yayınlanan sürüm bir NULL_store paketi değil.", "La version publiée n'est pas un paquet NULL_store.", "La versione pubblicata non è un pacchetto NULL_store.", "A kiadás nem NULL_store csomag." },
    { "Names list", "Lista de nomes", "Lista de nombres", "Ad listesi", "Liste des noms", "Elenco dei nomi", "Névlista" },
    { "Update names", "Atualizar nomes", "Actualizar nombres", "Ad listesini güncelle", "Mettre à jour les noms", "Aggiorna i nomi", "Névlista frissítése" },
    { "Bundled list", "Lista incluída", "Lista incluida", "Yerleşik liste", "Liste intégrée", "Elenco incluso", "Beépített lista" },
    { "Updated list", "Lista atualizada", "Lista actualizada", "Liste güncel", "Liste mise à jour", "Elenco aggiornato", "Frissített lista" },
    { "Downloading names…", "Baixando nomes…", "Descargando nombres…", "Adlar indiriliyor…", "Téléchargement des noms…", "Download dei nomi…", "Nevek letöltése…" },
    { "Names list updated", "Lista de nomes atualizada", "Lista de nombres actualizada", "Ad listesi güncellendi", "Liste des noms mise à jour", "Elenco dei nomi aggiornato", "A névlista frissült" },
    { "Could not reach the names list. Retry.", "Não foi possível acessar a lista de nomes. Tente de novo.", "No se pudo acceder a la lista de nombres. Reintente.", "Ad listesine ulaşılamadı. Yeniden deneyin.", "Impossible de joindre la liste des noms. Réessayez.", "Impossibile raggiungere l'elenco dei nomi. Riprova.", "A névlista nem érhető el. Próbálja újra." },
    { "Could not update the names list. Retry.", "Não foi possível atualizar a lista de nomes. Tente de novo.", "No se pudo actualizar la lista de nombres. Reintente.", "Ad listesi güncellenemedi. Yeniden deneyin.", "Impossible de mettre à jour la liste des noms. Réessayez.", "Impossibile aggiornare l'elenco dei nomi. Riprova.", "A névlista frissítése nem sikerült. Próbálja újra." },
    { "The names list is not valid. Retry.", "A lista de nomes não é válida. Tente de novo.", "La lista de nombres no es válida. Reintente.", "Ad listesi geçerli değil. Yeniden deneyin.", "La liste des noms n'est pas valide. Réessayez.", "L'elenco dei nomi non è valido. Riprova.", "A névlista érvénytelen. Próbálja újra." },
    { "Already installed on this PS4", "Já instalado neste PS4", "Ya instalado en este PS4", "Bu PS4'te zaten yüklü", "Déjà installé sur cette PS4", "Già installato su questa PS4", "Már telepítve van ezen a PS4-en" },
    { "The names list failed its SHA-256 check. Retry.", "A lista de nomes falhou na verificação SHA-256. Tente de novo.", "La lista de nombres no superó la verificación SHA-256. Reintente.", "Ad listesi SHA-256 denetimini geçemedi. Yeniden deneyin.", "La liste des noms a échoué au contrôle SHA-256. Réessayez.", "L'elenco dei nomi non ha superato il controllo SHA-256. Riprova.", "A névlista nem felelt meg a SHA-256 ellenőrzésnek. Próbálja újra." },
    { "The names download stopped. Retry.", "O download da lista de nomes parou. Tente de novo.", "La descarga de la lista de nombres se detuvo. Reintente.", "Ad listesi indirmesi durdu. Yeniden deneyin.", "Le téléchargement de la liste des noms s'est arrêté. Réessayez.", "Il download dell'elenco dei nomi si è interrotto. Riprova.", "A névlista letöltése megszakadt. Próbálja újra." },
    { "Could not save the names list. Check internal storage.", "Não foi possível salvar a lista de nomes. Verifique o armazenamento interno.", "No se pudo guardar la lista de nombres. Revise el almacenamiento interno.", "Ad listesi kaydedilemedi. Dahili depolamayı kontrol edin.", "Impossible d'enregistrer la liste des noms. Vérifiez le stockage interne.", "Impossibile salvare l'elenco dei nomi. Controlla la memoria interna.", "A névlistát nem sikerült menteni. Ellenőrizze a belső tárhelyet." },
    { "Build {0} is installing", "Build {0} está sendo instalada", "Instalando la build {0}", "Sürüm {0} yükleniyor", "Installation de la build {0}", "Installazione della build {0}", "{0}. build telepítése folyamatban" },
    { "NULL_store build {0} is being installed by the system.", "O NULL_store build {0} está sendo instalado pelo sistema.", "NULL_store build {0} se está instalando en el sistema.", "NULL_store sürüm {0} sistem tarafından yükleniyor.", "NULL_store build {0} est en cours d'installation par le système.", "NULL_store build {0} è in installazione dal sistema.", "A NULL_store {0}. build telepítését végzi a rendszer." },
    { "Build {0} saved  \xC2\xB7  install it with Package Installer", "Build {0} salva  \xC2\xB7  instale com o Package Installer", "Build {0} guardada  \xC2\xB7  instálala con Package Installer", "Sürüm {0} kaydedildi  \xC2\xB7  Package Installer ile yükle", "Build {0} enregistrée  \xC2\xB7  installez-la avec Package Installer", "Build {0} salvata  \xC2\xB7  installala con Package Installer", "{0}. build mentve  \xC2\xB7  telepítsd a Package Installerrel" },
    { "NULL_store build {0} is available. Open Settings to install it.", "NULL_store build {0} disponível. Abra as Configurações para instalar.", "NULL_store build {0} disponible. Abre Ajustes para instalarla.", "NULL_store sürüm {0} mevcut. Yüklemek için Ayarlar'ı aç.", "NULL_store build {0} disponible. Ouvrez les Paramètres pour l'installer.", "NULL_store build {0} disponibile. Apri le Impostazioni per installarla.", "Elérhető a NULL_store {0}. buildje. A telepítéshez nyisd meg a Beállításokat." },
    { "NULL_store build {0} is saved as /data/pkg/NULL_store-update.pkg. Close the store and install it with the GoldHEN Package Installer.", "O NULL_store build {0} foi salvo em /data/pkg/NULL_store-update.pkg. Feche a loja e instale-o com o GoldHEN Package Installer.", "NULL_store build {0} se guardó en /data/pkg/NULL_store-update.pkg. Cierra la tienda e instálalo con GoldHEN Package Installer.", "NULL_store sürüm {0}, /data/pkg/NULL_store-update.pkg olarak kaydedildi. Mağazayı kapat ve GoldHEN Package Installer ile yükle.", "NULL_store build {0} est enregistré dans /data/pkg/NULL_store-update.pkg. Fermez la boutique et installez-le avec GoldHEN Package Installer.", "NULL_store build {0} è salvato in /data/pkg/NULL_store-update.pkg. Chiudi lo store e installalo con GoldHEN Package Installer.", "A NULL_store {0}. buildje ide került: /data/pkg/NULL_store-update.pkg. Zárd be a store-t, és telepítsd a GoldHEN Package Installerrel." },
    { "Turn on / off", "Ligar / desligar", "Activar / desactivar", "Aç / kapat", "Activer / désactiver", "Attiva / disattiva", "Be / ki" },
    { "Enter key", "Digitar chave", "Introducir clave", "Anahtarı gir", "Saisir la clé", "Inserisci chiave", "Kulcs megadása" },
    { "Group listings", "Agrupar listagens", "Agrupar listados", "Girişleri grupla", "Regrouper les listes", "Raggruppa le voci", "Találatok csoportosítása" },
    { "Separate listings", "Separar listagens", "Separar listados", "Girişleri ayır", "Séparer les listes", "Separa le voci", "Találatok szétválasztása" },
    { "Tick source", "Marcar fonte", "Marcar fuente", "Kaynağı işaretle", "Cocher la source", "Seleziona fonte", "Forrás jelölése" },
    { "Choose files to extract", "Escolher arquivos para extrair", "Elegir archivos para extraer", "Çıkarılacak dosyaları seç", "Choisir les fichiers à extraire", "Scegli i file da estrarre", "Kibontandó fájlok kiválasztása" },
    { "Reading archive contents", "Lendo o conteúdo dos arquivos", "Leyendo el contenido de los archivos", "Arşiv içeriği okunuyor", "Lecture du contenu des archives", "Lettura del contenuto degli archivi", "Archívum tartalmának olvasása" },
    { "Extract ticked", "Extrair marcados", "Extraer marcados", "İşaretlileri çıkar", "Extraire les cochés", "Estrai i selezionati", "Kijelöltek kibontása" },
    { "All / none", "Todos / nenhum", "Todos / ninguno", "Tümü / hiçbiri", "Tout / aucun", "Tutti / nessuno", "Mind / egyik sem" },
    { "Tick", "Marcar", "Marcar", "İşaretle", "Cocher", "Seleziona", "Jelölés" },
    { "Tick at least one file.", "Marque pelo menos um arquivo.", "Marca al menos un archivo.", "En az bir dosya işaretleyin.", "Cochez au moins un fichier.", "Seleziona almeno un file.", "Jelöljön ki legalább egy fájlt." },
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
    { "Connect a controller to browse the catalog.", "Conecte um controle para navegar no catálogo.", "Conecta un mando para explorar el catálogo.", "Kataloğa göz atmak için bir kumanda bağla.", "Connectez une manette pour parcourir le catalogue.", "Collega un controller per sfogliare il catalogo.", "Csatlakoztass kontrollert a katalógus böngészéséhez." },
    { "Download removed. Its files are being deleted.", "Download removido. Os arquivos estão sendo excluídos.", "Descarga eliminada. Se están borrando sus archivos.", "İndirme kaldırıldı. Dosyaları siliniyor.", "Téléchargement retiré. Ses fichiers sont en cours de suppression.", "Download rimosso. I suoi file vengono eliminati.", "Letöltés eltávolítva. A fájljai törlődnek." },
    { "Refreshing the catalogue.", "Atualizando o catálogo.", "Actualizando el catálogo.", "Katalog yenileniyor.", "Actualisation du catalogue.", "Aggiornamento del catalogo.", "A katalógus frissül." },
    { "Debrid key saved.", "Chave Debrid salva.", "Clave Debrid guardada.", "Debrid anahtarı kaydedildi.", "Clé Debrid enregistrée.", "Chiave Debrid salvata.", "Debrid-kulcs mentve." },
    { "Debrid key removed.", "Chave Debrid removida.", "Clave Debrid eliminada.", "Debrid anahtarı kaldırıldı.", "Clé Debrid supprimée.", "Chiave Debrid rimossa.", "Debrid-kulcs törölve." },
    { "Or enter the key from your phone:", "Ou insira a chave pelo celular:", "O introduce la clave desde tu teléfono:", "Ya da anahtarı telefonundan gir:", "Ou saisissez la clé depuis votre téléphone :", "Oppure inserisci la chiave dal telefono:", "Vagy add meg a kulcsot a telefonodról:" },
    { "Could not save the Debrid key.", "Não foi possível salvar a chave Debrid.", "No se pudo guardar la clave Debrid.", "Debrid anahtarı kaydedilemedi.", "Impossible d'enregistrer la clé Debrid.", "Impossibile salvare la chiave Debrid.", "A Debrid-kulcs mentése nem sikerült." },
    { "Could not save settings. Check storage permissions.", "Não foi possível salvar as configurações. Verifique o armazenamento.", "No se pudieron guardar los ajustes. Revisa el almacenamiento.", "Ayarlar kaydedilemedi. Depolamayı kontrol et.", "Impossible d'enregistrer les paramètres. Vérifiez le stockage.", "Impossibile salvare le impostazioni. Controlla la memoria.", "A beállítások mentése nem sikerült. Ellenőrizd a tárhely jogosultságait." },
    { "Could not save favorites. Check storage permissions.", "Não foi possível salvar os favoritos. Verifique o armazenamento.", "No se pudieron guardar los favoritos. Revisa el almacenamiento.", "Favoriler kaydedilemedi. Depolamayı kontrol et.", "Impossible d'enregistrer les favoris. Vérifiez le stockage.", "Impossibile salvare i preferiti. Controlla la memoria.", "A kedvencek mentése nem sikerült. Ellenőrizd a tárhely jogosultságait." },
    { "Another PS4 dialog is open. Close it first.", "Outra janela do PS4 está aberta. Feche-a primeiro.", "Hay otra ventana del PS4 abierta. Ciérrala primero.", "Başka bir PS4 penceresi açık. Önce onu kapat.", "Une autre fenêtre PS4 est ouverte. Fermez-la d'abord.", "C'è un'altra finestra PS4 aperta. Chiudila prima.", "Egy másik PS4-párbeszédablak nyitva van. Előbb zárd be." },
    { "Already in Downloads. Resume the existing entry with X.", "Já está nos downloads. Retome o item existente com X.", "Ya está en descargas. Reanuda la entrada existente con X.", "Zaten indirmelerde. Mevcut kaydı X ile sürdür.", "Déjà dans les téléchargements. Reprenez l'entrée existante avec X.", "Già nei download. Riprendi la voce esistente con X.", "Már a letöltések között van. Folytasd a meglévőt az X gombbal." },
    { "Restored the existing download instead of adding a duplicate.", "O download existente foi restaurado em vez de duplicado.", "Se restauró la descarga existente en lugar de duplicarla.", "Kopya eklemek yerine mevcut indirme geri yüklendi.", "Le téléchargement existant a été restauré au lieu d'un doublon.", "È stato ripristinato il download esistente invece di duplicarlo.", "Duplikátum helyett a meglévő letöltés állt vissza." },
    { "Download history is full.", "O histórico de downloads está cheio.", "El historial de descargas está lleno.", "İndirme geçmişi dolu.", "L'historique des téléchargements est plein.", "La cronologia dei download è piena.", "A letöltési előzmények megteltek." },
    { "Could not read the game page. Check internet and retry.", "Não foi possível ler a página do jogo. Verifique a internet e tente de novo.", "No se pudo leer la página del juego. Revisa internet y reinténtalo.", "Oyun sayfası okunamadı. İnterneti kontrol edip tekrar dene.", "Impossible de lire la page du jeu. Vérifiez la connexion et réessayez.", "Impossibile leggere la pagina del gioco. Controlla internet e riprova.", "A játék oldala nem olvasható. Ellenőrizd az internetet, és próbáld újra." },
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
    { "Deleting downloaded files", "Excluindo os arquivos baixados", "Borrando los archivos descargados", "İndirilen dosyalar siliniyor", "Suppression des fichiers téléchargés", "Eliminazione dei file scaricati", "Letöltött fájlok törlése" },
    { "Stopping before deleting downloaded files", "Parando antes de excluir os arquivos", "Deteniendo antes de borrar los archivos", "Dosyalar silinmeden önce durduruluyor", "Arrêt avant la suppression des fichiers", "Arresto prima di eliminare i file", "Leállítás a letöltött fájlok törlése előtt" },
    { "Removed; downloaded files deleted", "Removido; arquivos excluídos", "Eliminado; archivos borrados", "Kaldırıldı; dosyalar silindi", "Retiré ; fichiers supprimés", "Rimosso; file eliminati", "Eltávolítva; a letöltött fájlok törölve" },
    { "Cancelled; files kept on disk", "Cancelado; arquivos mantidos", "Cancelado; archivos conservados", "İptal edildi; dosyalar korundu", "Annulé ; fichiers conservés", "Annullato; file mantenuti", "Megszakítva; a fájlok a lemezen maradtak" },
    { "No peers answered. Retry later or try another source.", "Nenhum peer respondeu. Tente mais tarde ou use outra fonte.", "Ningún par respondió. Reinténtalo más tarde o usa otra fuente.", "Hiçbir eş yanıt vermedi. Sonra tekrar dene ya da başka bir kaynak kullan.", "Aucun pair n'a répondu. Réessayez plus tard ou choisissez une autre source.", "Nessun peer ha risposto. Riprova più tardi o usa un'altra fonte.", "Egy peer sem válaszolt. Próbáld később, vagy válassz másik forrást." },
    { "Background service is starting. Retry when startup finishes.", "O serviço em segundo plano está iniciando. Tente quando terminar.", "El servicio en segundo plano se está iniciando. Reinténtalo al terminar.", "Arka plan hizmeti başlıyor. Bitince tekrar dene.", "Le service d'arrière-plan démarre. Réessayez ensuite.", "Il servizio in background si sta avviando. Riprova al termine.", "A háttérszolgáltatás indul. Próbáld újra, ha az indulás befejeződött." },
    { "Could not fetch a valid torrent file in NULL_store. Check the network log and retry.", "Não foi possível obter um torrent válido. Veja o log de rede e tente de novo.", "No se pudo obtener un torrent válido. Revisa el registro de red y reinténtalo.", "Geçerli bir torrent dosyası alınamadı. Ağ günlüğüne bakıp tekrar dene.", "Impossible d'obtenir un torrent valide. Consultez le journal réseau et réessayez.", "Impossibile ottenere un torrent valido. Controlla il log di rete e riprova.", "A NULL_store nem tudott érvényes torrent fájlt lekérni. Nézd meg a hálózati naplót, és próbáld újra." },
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
    case 2:  // French
    case 22: // French (Canada)
        return Language::French;
    case 5: return Language::Italian;
    case 24: return Language::Hungarian;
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
