#pragma once
#include "catalog_groups.h"
#include <cstring>

// Longest description kept, in bytes. The game page shows twelve lines, which
// hold about 1950 English or 1700 Cyrillic characters, so 4000 bytes covers
// both; text past the lines it fills ends with "...".
constexpr size_t kMaxDescriptionBytes = 4000;
// Cuts `text` to at most `maxBytes` bytes without splitting a UTF-8 character.
inline std::string truncateUtf8(std::string text, size_t maxBytes) {
    if (text.size() <= maxBytes) return text;
    size_t cut = maxBytes;
    // text[cut] is the first dropped byte; a continuation byte there means the
    // character that starts earlier does not fit, so drop it as well.
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    text.resize(cut);
    while (!text.empty() && text.back() == ' ') text.pop_back();
    return text;
}

// Values in catalogue pages are untrusted. Keep foreign-language prose out of
// the UI and translate only the fixed vocabulary we can identify reliably.
inline bool hasCyrillic(const std::string& text) {
    for(size_t i=0;i<text.size();){
        unsigned ch=(unsigned char)text[i++];
        unsigned length=ch<128?0:ch<224?1:ch<240?2:3;
        if(!length)continue;
        ch&=(1u<<(6-length))-1;
        if(i+length>text.size())return true;
        while(length--)ch=(ch<<6)|((unsigned char)text[i++]&63);
        if((ch>=0x400&&ch<=0x52f)||(ch>=0x2de0&&ch<=0x2dff)||
           (ch>=0xa640&&ch<=0xa69f)||(ch>=0x1c80&&ch<=0x1c8f))return true;
    }
    return false;
}
inline std::string englishText(const std::string& text,const std::string& fallback={}) {
    return hasCyrillic(text)?fallback:text;
}
inline std::string displayGameTitle(const std::string& title) {
    auto clean=englishText(title);
    if(!clean.empty())return clean;
    // A translated title must come from a verified match. Preserve a product
    // identifier when available so two unlocalized titles can be told apart.
    auto id=listingTitle(title).productId;
    for(char& ch:id)ch=toupper((unsigned char)ch);
    return id.empty()?"Untitled PS4 listing":"PS4 listing "+id;
}
struct ListingDetails {
    std::string titleId,version,firmware,region,genres,developer,publisher,company,screen,audio,size,year,description;
    std::vector<std::pair<std::string,std::string>> fields;
    int seeds=-1,leeches=-1;
    bool empty() const {
        return titleId.empty()&&version.empty()&&firmware.empty()&&region.empty()&&genres.empty()&&
               developer.empty()&&publisher.empty()&&company.empty()&&screen.empty()&&audio.empty()&&
               size.empty()&&year.empty()&&description.empty()&&fields.empty()&&seeds<0&&leeches<0;
    }
};
inline std::string detailField(const std::string& html,const std::string& label) {
    auto start=html.find(label);
    if(start==std::string::npos)return {};
    start+=label.size();
    auto end=html.find_first_of("\r\n",start);
    for(const char* term:{"<br","</li","</div","</p","</font"}){
        auto boundary=html.find(term,start);
        if(boundary<end)end=boundary;
    }
    auto value=plain(html.substr(start,std::min<size_t>(350,end-start)));
    size_t first=value.find_first_not_of(" :");
    return first==std::string::npos?std::string():value.substr(first);
}
inline std::string detailFieldAny(const std::string& html,std::initializer_list<const char*> labels) {
    for(auto* label:labels){
        auto value=detailField(html,label);
        if(!value.empty())return value;
    }
    return {};
}
inline std::string detailDescription(const std::string& html) {
    size_t start = std::string::npos;
    size_t labelEnd = 0;
    for (const char* label : {"Описание:</b>", "Описание: </b>", "Описание:</span>", "Описание:"}) {
        const auto at = html.find(label);
        if (at != std::string::npos && (start == std::string::npos || at < start)) {
            start = at;
            labelEnd = at + strlen(label);
        }
    }
    if (start != std::string::npos) {
        size_t end = html.size();
        for (const char* label : {"Дополнительная информация:", "Скриншоты", "Инструкция по установке",
                                  "Скачать торрент", "Размер раздачи:"}) {
            const auto at = html.find(label, labelEnd);
            if (at != std::string::npos) end = std::min(end, at);
        }
        std::string body = html.substr(labelEnd, end - labelEnd);
        for (const char* marker : {"</p>", "<p", "<br", "</div>"}) {
            size_t at = 0;
            while ((at = body.find(marker, at)) != std::string::npos) {
                const auto close = marker[1] == 'p' || marker[1] == 'b' ? body.find('>', at) : at + strlen(marker) - 1;
                if (close == std::string::npos) break;
                body.replace(at, close - at + 1, " ");
                ++at;
            }
        }
        std::string value = plain(body);
        value.erase(std::unique(value.begin(), value.end(), [](char a, char b) { return a == ' ' && b == ' '; }), value.end());
        return truncateUtf8(value, kMaxDescriptionBytes);
    }
    // Some built-in sources expose only a short description in standard page
    // metadata. Prefer the actual post body above when it is available.
    for (const char* key : {"name=\"description\"", "property=\"og:description\"",
                            "name=\"twitter:description\""}) {
        size_t at = 0;
        while ((at = html.find("<meta", at)) != std::string::npos) {
            const auto end = html.find('>', at);
            if (end == std::string::npos) break;
            const auto tag = html.substr(at, end - at + 1);
            at = end + 1;
            if (tag.find(key) == std::string::npos) continue;
            auto value = attr(tag, "content");
            if (!value.empty()) return truncateUtf8(value, kMaxDescriptionBytes);
        }
    }
    return {};
}
inline std::string metadataLower(std::string text){
    text=lower(text);
    for(size_t i=0;i+1<text.size();++i){
        auto first=(unsigned char)text[i],second=(unsigned char)text[i+1];
        if(first!=0xd0)continue;
        if(second>=0x90&&second<=0x9f)text[i+1]=char(second+0x20);
        else if(second>=0xa0&&second<=0xaf){text[i]=char(0xd1);text[i+1]=char(second-0x20);}
        else if(second==0x81){text[i]=char(0xd1);text[i+1]=char(0x91);}
    }
    return text;
}
inline std::string mappedWords(std::string input,
                              std::initializer_list<std::pair<const char*,const char*>> words,
                              bool keepEnglish=false) {
    std::replace(input.begin(),input.end(),'/',',');
    std::set<std::string> seen;
    std::string result;
    for(size_t pos=0;pos<input.size();){
        auto end=input.find(',',pos);
        auto token=plain(input.substr(pos,end-pos));
        auto key=metadataLower(token);
        std::string english;
        for(const auto& pair:words)if(key==pair.first){english=pair.second;break;}
        if(english.empty()&&keepEnglish&&token!="-"&&token.size()<45)english=englishText(token);
        if(!english.empty()&&seen.insert(english).second){
            if(!result.empty())result+=", ";
            result+=english;
        }
        if(end==std::string::npos)break;
        pos=end+1;
    }
    return result;
}
inline std::string languages(const std::string& value) {
    auto label=mappedWords(value,{{"eng","English"},{"english","English"},{"английский","English"},
        {"rus","Russian"},{"russian","Russian"},{"русский","Russian"},{"jpn","Japanese"},
        {"japanese","Japanese"},{"японский","Japanese"},{"multi","Multiple languages"},
        {"французский","French"},{"немецкий","German"},{"испанский","Spanish"},
        {"итальянский","Italian"},{"португальский","Portuguese"},{"польский","Polish"}},true);
    if(label=="Russian, Multiple languages"||label=="Multiple languages, Russian")
        return "Multiple languages";
    return label;
}
inline std::string numericField(const std::string& value,const std::string& extras) {
    return !value.empty()&&value.size()<=16&&value.find_first_of("0123456789")!=std::string::npos&&
           value.find_first_not_of("0123456789"+extras)==std::string::npos?value:std::string();
}
inline int swarmCount(const std::string& value) {
    if(value.empty()||value.size()>9||value.find_first_not_of("0123456789")!=std::string::npos)return -1;
    return atoi(value.c_str());
}
inline ListingDetails parseListingDetails(const std::string& html,int source) {
    ListingDetails d;
    if(source<1)return d;
    const Source* provider = sourceSnapshot()->at(source);
    if (provider && provider->kind == SourceKind::Custom) {
        size_t at = 0;
        while (d.fields.size() < 64 && (at = html.find("<meta", at)) != std::string::npos) {
            const size_t end = html.find('>', at);
            if (end == std::string::npos) break;
            const std::string tag = html.substr(at, end - at + 1);
            at = end + 1;
            const std::string name = attr(tag, "name");
            if (name == "nullstore-description") {
                const std::string value = attr(tag, "content");
                if (!value.empty()) d.description = truncateUtf8(value, kMaxDescriptionBytes);
                continue;
            }
            if (name != "nullstore-field") continue;
            const std::string label = attr(tag, "data-label");
            const std::string value = attr(tag, "content");
            if (label.empty() || value.empty() || label.size() > 64 || value.size() > 512) continue;
            d.fields.emplace_back(label, value);
            if (label == "Version") d.version = value;
            if (label == "Disc code" && value.size() == 9) d.titleId = value;
        }
        return d;
    }
    d.description = detailDescription(html);
    // Match only field labels followed by markup so a commentary or SEO tag
    // cannot accidentally populate structured fields.
    const auto field=[&](std::initializer_list<const char*> labels){return detailFieldAny(html,labels);};
    const auto product=field({"Код диска:</b>","Код диска:"});
    if(product.size()>=9&&product.compare(0,4,"CUSA")==0&&
       product.substr(4,5).find_first_not_of("0123456789")==std::string::npos)d.titleId=product.substr(0,9);
    d.version=numericField(field({"Версия игры</b>:","Версия игры:</b>","Версия игры:"}),".");
    d.firmware=numericField(field({"Минимальная версия прошивки:</b>","Минимальная версия прошивки:"}),". +");
    const auto region=englishText(field({"Регион игры:</b>","Регион игры:"}));
    if(region=="EUR"||region=="USA"||region=="JPN"||region=="ASIA"||region=="GLOBAL")d.region=region;
    d.genres=mappedWords(field({"Жанр:</span>","Жанр: </b>","Жанр:</b>"}),
        {{"экшен","Action"},{"приключения","Adventure"},{"приключение","Adventure"},{"хоррор","Horror"},
        {"ужасы","Horror"},{"ролевые","RPG"},{"рпг","RPG"},{"пошаговые","Turn-based"},{"гонки","Racing"},
        {"спортивные","Sports"},{"симуляторы","Simulation"},{"стратегии","Strategy"},
        {"головоломки","Puzzle"},{"платформеры","Platformer"},{"драки","Fighting"},
        {"шутер","Shooter"},{"выживание","Survival"},{"инди","Indie"}},true);
    d.developer=englishText(field({"Разработчик:</span>","Разработчик:</b>"}));
    d.publisher=englishText(field({"Издатель:</span>","Издатель:</b>","Издательство:</b>"}));
    d.company=englishText(field({"Разработчик / Издатель:</span>"}));
    d.screen=languages(field({"Язык интерфейса:</span>","Интерфейс:</span>","Язык интерфейса игры:</b>","Язык интерфейса:</b>"}));
    d.audio=languages(field({"Язык озвучки:</span>","Озвучка:</span>","Язык озвучки</b>:","Язык озвучки:</b>"}));
    d.year=numericField(field({"Дата выхода:</span>","Год выпуска: </b>","Год выпуска:</b>"}),"");
    if(d.year.size()!=4)d.year.clear();
    auto size=englishText(field({"Размер:</span>","Размер раздачи:</b>","page__subtitle--dl\">Размер:"}));
    if(size.size()<24&&sizeMB(size)>0)d.size=size;
    d.seeds=swarmCount(field({"data-stat=\"seeders\">","Сиды:</span>","Сиды:</b>","Seeders:</span>"}));
    d.leeches=swarmCount(field({"data-stat=\"leechers\">","Личи:</span>","Личи:</b>","Leechers:</span>"}));
    return d;
}
struct EnglishOverview {std::string title,summary,genre,publisher,players;};
inline EnglishOverview englishOverview(const std::string& title) {
    // Original summaries checked against the corresponding English PS Store
    // product pages. Exact normalized matches keep editions and sequels apart.
    const auto key=listingTitle(title).key;
    if(key=="sugar rush rescue")return {"Sugar Rush Rescue",
        "Colby and Jack explore a candy forest after a giant owl snatches Colby's sister. Work together to dodge enemies and navigate traps across a retro adventure built for local co-op.",
        "Adventure","Cascadia Games LLC","1–2 players"};
    if(key=="bubsy 4d")return {"Bubsy 4D",
        "Take Bubsy across alien worlds in a 3D platforming adventure. Collect yarn, outmaneuver robotic sheep, and use glide and hairball moves to find shortcuts and improve your time trials.",
        "Action / Platformer","Atari","1 player"};
    if(key=="dying light: definitive edition"||key=="dying light definitive edition")return {"Dying Light: Definitive Edition",
        "Explore a quarantined city on foot and by rooftop, scavenging by day and surviving more dangerous infected after dark. This edition includes The Following and additional expansions and content.",
        "Action / Survival horror","Warner Bros. Interactive","1 player / Up to 4 online"};
    if(key=="scarlet nexus")return {"SCARLET NEXUS",
        "Follow Yuito or Kasane in a future where soldiers use psychic powers against creatures called the Others. Combine telekinesis with close-range attacks and borrow abilities from squadmates.",
        "Action RPG","Bandai Namco Entertainment","1 player"};
    if(key=="dragon quest xi: echoes of an elusive age")return {"Dragon Quest XI: Echoes of an Elusive Age",
        "Travel across Erdrea as the Luminary, a young hero hunted for the power he carries. Recruit companions, explore towns and dungeons, and take on monsters in turn-based battles.",
        "Role-playing / Adventure","Square Enix",""};
    return {};
}
