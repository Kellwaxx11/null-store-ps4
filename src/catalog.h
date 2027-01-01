#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cctype>
#include "source_model.h"
struct Game { int id=0; std::string title,year,size,url,image; };
struct TorrentLink {std::string title,url;};
inline std::string readFile(const std::string&p) { FILE*f=fopen(p.c_str(),"rb"); if(!f)return ""; std::string s; char b[8192]; size_t n; while((n=fread(b,1,sizeof b,f)))s.append(b,n); fclose(f); return s; }
inline bool writeFile(const std::string&p,const std::string&s) { FILE*f=fopen((p+".tmp").c_str(),"wb");if(!f)return false; bool ok=fwrite(s.data(),1,s.size(),f)==s.size(); if(fclose(f))ok=false; 
#ifdef _WIN32
    if(ok)remove(p.c_str()); // Windows does not rename over an existing file (host tests only)
#endif
    if(ok)ok=rename((p+".tmp").c_str(),p.c_str())==0;return ok; }
inline std::string utf8(unsigned c) {std::string o;if(c<128)o+=char(c);else if(c<2048){o+=char(192|(c>>6));o+=char(128|(c&63));}else if(c<65536){o+=char(224|(c>>12));o+=char(128|((c>>6)&63));o+=char(128|(c&63));}else if(c<=0x10ffff){o+=char(240|(c>>18));o+=char(128|((c>>12)&63));o+=char(128|((c>>6)&63));o+=char(128|(c&63));}return o;}
inline std::string decode(std::string s) {
    size_t p=0; while((p=s.find('&',p))!=std::string::npos){auto e=s.find(';',p);if(e==std::string::npos||e-p>12){++p;continue;}auto k=s.substr(p+1,e-p-1);std::string r;
    if(k=="amp")r="&";else if(k=="quot")r="\"";else if(k=="apos"||k=="#039")r="'";else if(k=="lt")r="<";else if(k=="gt")r=">";else if(k=="nbsp")r=" ";else if(k.size()>1&&k[0]=='#')r=utf8(strtoul(k.c_str()+(k[1]=='x'||k[1]=='X'?2:1),0,(k[1]=='x'||k[1]=='X')?16:10));else{++p;continue;}s.replace(p,e-p+1,r);p+=r.size();}return s;
}
inline std::string attr(const std::string&t,const std::string&key) {
    size_t p=0;while((p=t.find(key,p))!=std::string::npos){size_t k=p+key.size();if((p&& !isspace((unsigned char)t[p-1]))||(k<t.size()&&!isspace((unsigned char)t[k])&&t[k]!='=')){p=k;continue;}while(k<t.size()&&isspace((unsigned char)t[k]))++k;if(k>=t.size()||t[k++]!='='){p=k;continue;}while(k<t.size()&&isspace((unsigned char)t[k]))++k;if(k>=t.size())return "";char q=t[k]; if(q=='\"'||q=='\''){auto e=t.find(q,++k);return decode(t.substr(k,e-k));}auto e=t.find_first_of(" >\t\r\n",k);return decode(t.substr(k,e-k));}return "";
}
inline bool hasClass(const std::string&t,const std::string&c){return (" "+attr(t,"class")+" ").find(" "+c+" ")!=std::string::npos;}
inline std::string plain(const std::string&s){std::string o;bool tag=false;for(char c:s){if(c=='<')tag=true;else if(c=='>')tag=false;else if(!tag)o+=c;}o=decode(o);for(char&c:o)if(c=='\n'||c=='\r'||c=='\t')c=' ';auto a=o.find_first_not_of(' ');if(a==std::string::npos)return "";return o.substr(a,o.find_last_not_of(' ')-a+1);}
inline std::string serialize(const std::vector<Game>&v){std::string s;for(auto&g:v){s+=std::to_string(g.id);for(auto x:{g.title,g.year,g.size,g.url,g.image}){for(char&c:x)if(c=='\t'||c=='\r'||c=='\n')c=' ';s+='\t';s+=x;}s+='\n';}return s;}
inline std::string lower(std::string s){for(char&c:s)if((unsigned char)c<128)c=tolower((unsigned char)c);return s;}
// PS4 Torrent assigns numeric post IDs to guides as well as games. Use
// the original slug before the UI strips Cyrillic and groups titles as "PS4".
// Other providers routinely omit a date or size, and title IDs are optional.
inline bool nonGameListing(const Game& game, SourceKind kind) {
    if (kind != SourceKind::PS4Torrent || !game.year.empty() || !game.size.empty()) return false;
    const auto path = game.url.substr(0, game.url.find_first_of("?#"));
    const auto file = lower(path.substr(path.find_last_of('/') + 1));
    const auto numberEnd = file.find_first_not_of("0123456789");
    if (numberEnd > 0 && numberEnd < file.size() && file[numberEnd] == '-') {
        const auto slug = file.substr(numberEnd + 1);
        for (const char* prefix : {"kak-", "kakie-", "pochemu-", "reklama-", "sponsored-"})
            if (slug.rfind(prefix, 0) == 0) return true;
    }
    const auto title = lower(game.title);
    if (title.find("ps4") != std::string::npos || title.find("playstation 4") != std::string::npos) {
        for (const char* prefix : {"Как ", "как ", "Какие ", "какие ", "Почему ", "почему "})
            if (title.rfind(prefix, 0) == 0) return true;
    }
    return title == "ps4" || title == "playstation 4" || title == "advertisement" ||
           title == "Реклама" || title == "реклама";
}

inline std::vector<Game> loadCatalog(const std::string& data, const SourceTable& table = *sourceSnapshot()) {
    std::vector<Game> games;
    size_t pos = 0;
    while (pos < data.size()) {
        auto end = data.find('\n', pos);
        if (end == std::string::npos) end = data.size();
        const auto line = data.substr(pos, end - pos);
        pos = end + 1;
        std::vector<std::string> fields;
        size_t start = 0;
        for (;;) {
            const auto tab = line.find('\t', start);
            fields.push_back(line.substr(start, tab - start));
            if (tab == std::string::npos) break;
            start = tab + 1;
        }
        if (fields.size() != 6) continue;
        Game game{atoi(fields[0].c_str()), fields[1], fields[2], fields[3], fields[4], fields[5]};
        const auto* source = table.at(table.indexForURL(game.url));
        if (game.id <= 0 || game.title.empty() || !source || nonGameListing(game, source->kind)) continue;
        if (!table.indexForURL(game.image)) game.image.clear();
        games.push_back(std::move(game));
    }
    return games;
}
inline double sizeMB(std::string size){
    std::replace(size.begin(),size.end(),',','.');
    char* end=nullptr;
    const double number=strtod(size.c_str(),&end);
    while(*end==' ')++end;
    const auto unit=lower(end);
    if(unit=="tb")return number*1024*1024;
    if(unit=="gb")return number*1024;
    if(unit=="mb")return number;
    if(unit=="kb")return number/1024;
    if(unit=="b")return number/(1024*1024);
    return 0;
}
