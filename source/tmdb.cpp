#include "tmdb.hpp"
#define JSON_NOEXCEPTION 1
#include "json.hpp"
#include <cctype>
#include <cstdlib>
#include <curl/curl.h>
#include "http_share.hpp"
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/stat.h>
#ifndef XS_TMDB_KEY
#define XS_TMDB_KEY ""
#endif
namespace xs {
namespace {
using Json=nlohmann::json;
#ifdef __SWITCH__
const char* key_path="sdmc:/config/xupertv-nx/tmdb.txt";
const char* cache_path="sdmc:/config/xupertv-nx/tmdb-cache.tsv";
const char* ca="sdmc:/switch/xuperswitch/cacert.pem";
#else
const char* key_path="tmdb.txt";
const char* cache_path="tmdb-cache.tsv";
const char* ca="cacert.pem";
#endif
std::string api_key(){
    static std::string key;static bool read=false;
    if(!read){read=true;key=XS_TMDB_KEY;std::ifstream f(key_path);std::string line;if(std::getline(f,line)){while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.pop_back();if(line.size()>=16)key=line;}
        for(char c:key)if(!std::isalnum(static_cast<unsigned char>(c))&&c!='.'&&c!='_'&&c!='-'){key.clear();break;}}
    return key;
}
size_t receive(char* p,size_t s,size_t n,void* out){auto* b=static_cast<std::string*>(out);if(b->size()+s*n>256*1024)return 0;b->append(p,s*n);return s*n;}
bool get(const std::string& url,std::string& body){
    CURL* c=curl_easy_init();if(!c)return false;
    if(CURLSH* share=http_share())curl_easy_setopt(c,CURLOPT_SHARE,share);
    curl_easy_setopt(c,CURLOPT_URL,url.c_str());curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,4L);curl_easy_setopt(c,CURLOPT_TIMEOUT,6L);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);curl_easy_setopt(c,CURLOPT_WRITEDATA,&body);curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"");
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
    std::ifstream cert(ca);if(cert.good())curl_easy_setopt(c,CURLOPT_CAINFO,ca);
    curl_easy_setopt(c,CURLOPT_USERAGENT,"XuperTV-NX/0.15 (Nintendo Switch homebrew)");
    long code=0;const auto rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);curl_easy_cleanup(c);
    return rc==CURLE_OK&&code==200;
}
std::string escape(const std::string& s){std::string out;char buf[4];
    for(unsigned char c:s){if(std::isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~')out+=static_cast<char>(c);else{std::snprintf(buf,sizeof buf,"%%%02X",c);out+=buf;}}return out;}
// "Reproducir: X", "X (2024)", "X | T1 E2": keep the plain title for the search.
std::string clean(std::string t){
    if(t.rfind("Reproducir: ",0)==0)t.erase(0,12);
    for(const char* cut:{" | "," (","["}){const auto i=t.find(cut);if(i!=std::string::npos&&i>0)t.resize(i);}
    while(!t.empty()&&t.back()==' ')t.pop_back();return t;
}
std::string field(std::string s){for(char& c:s)if(c=='\t'||c=='\n'||c=='\r')c=' ';return s;}
std::map<std::string,TmdbInfo>& cache(){
    static std::map<std::string,TmdbInfo> m;static bool loaded=false;
    if(!loaded){loaded=true;std::ifstream f(cache_path);std::string line;const long now=static_cast<long>(std::time(nullptr));
        while(std::getline(f,line)){std::istringstream in(line);std::string k,when,b,p,y,r,o;
            if(!std::getline(in,k,'\t')||!std::getline(in,when,'\t')||!std::getline(in,b,'\t')||!std::getline(in,p,'\t')||!std::getline(in,y,'\t')||!std::getline(in,r,'\t'))continue;
            std::getline(in,o);if(now-std::atol(when.c_str())>30L*86400)continue;
            TmdbInfo i;i.backdrop=b;i.poster=p;i.year=y;i.rating=std::atof(r.c_str());i.overview=o;m[k]=i;}}
    return m;
}
void store(){
#ifdef __SWITCH__
    mkdir("sdmc:/config",0777);mkdir("sdmc:/config/xupertv-nx",0777);
#endif
    std::ofstream f(cache_path,std::ios::trunc);const long now=static_cast<long>(std::time(nullptr));size_t n=0;
    for(const auto& [k,i]:cache()){if(++n>400)break;f<<field(k)<<'\t'<<now<<'\t'<<i.backdrop<<'\t'<<i.poster<<'\t'<<i.year<<'\t'<<i.rating<<'\t'<<field(i.overview)<<'\n';}
}
}
bool tmdb_enabled(){return !api_key().empty();}
bool tmdb_lookup(const std::string& title,bool series,TmdbInfo& out){
    if(!tmdb_enabled())return false;
    const std::string name=clean(title);if(name.size()<2)return false;
    const std::string k=(series?"tv:":"movie:")+name;
    auto& m=cache();auto hit=m.find(k);if(hit!=m.end()){out=hit->second;return !out.backdrop.empty()||!out.poster.empty();}
    std::string body;
    const std::string url="https://api.themoviedb.org/3/search/"+std::string(series?"tv":"movie")+"?api_key="+api_key()+"&language=es-MX&include_adult=false&query="+escape(name);
    TmdbInfo info;
    if(get(url,body)){
        const Json j=Json::parse(body,nullptr,false);
        if(j.is_object()&&j.contains("results")&&j["results"].is_array()&&!j["results"].empty()){
            const Json& r=j["results"][0];
            auto str=[&](const char* f){return r.contains(f)&&r[f].is_string()?r[f].get<std::string>():std::string();};
            if(!str("backdrop_path").empty())info.backdrop="https://image.tmdb.org/t/p/w780"+str("backdrop_path");
            if(!str("poster_path").empty())info.poster="https://image.tmdb.org/t/p/w342"+str("poster_path");
            info.overview=str("overview");const std::string date=str(series?"first_air_date":"release_date");if(date.size()>=4)info.year=date.substr(0,4);
            if(r.contains("vote_average")&&r["vote_average"].is_number())info.rating=r["vote_average"].get<double>();
        }
    }else return false; // network error: try again next time, do not cache
    m[k]=info;store();out=info;
    return !info.backdrop.empty()||!info.poster.empty();
}
}
