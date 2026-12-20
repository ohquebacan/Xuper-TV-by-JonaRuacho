#include "logos.hpp"
#include <cctype>
#include <fstream>
#include <unordered_map>
#include <vector>
namespace xs {
namespace {
// UTF-8 Latin letters with accents -> ASCII (enough for Spanish and Portuguese names).
std::string fold(const std::string& in){
    static const std::pair<const char*,char> map[]={{"á",'a'},{"à",'a'},{"â",'a'},{"ã",'a'},{"ä",'a'},{"Á",'a'},{"À",'a'},{"Â",'a'},{"Ã",'a'},{"Ä",'a'},
        {"é",'e'},{"è",'e'},{"ê",'e'},{"ë",'e'},{"É",'e'},{"È",'e'},{"Ê",'e'},{"í",'i'},{"ì",'i'},{"î",'i'},{"ï",'i'},{"Í",'i'},
        {"ó",'o'},{"ò",'o'},{"ô",'o'},{"õ",'o'},{"ö",'o'},{"Ó",'o'},{"Ô",'o'},{"Õ",'o'},{"ú",'u'},{"ù",'u'},{"û",'u'},{"ü",'u'},{"Ú",'u'},{"Ü",'u'},
        {"ñ",'n'},{"Ñ",'n'},{"ç",'c'},{"Ç",'c'}};
    std::string out;
    for(size_t i=0;i<in.size();){
        const unsigned char c=static_cast<unsigned char>(in[i]);
        if(c<0x80){out+=static_cast<char>(std::tolower(c));++i;continue;}
        bool done=false;
        for(const auto& m:map){const std::string k=m.first;if(in.compare(i,k.size(),k)==0){out+=m.second;i+=k.size();done=true;break;}}
        if(!done){++i;while(i<in.size()&&(static_cast<unsigned char>(in[i])&0xC0)==0x80)++i;} // drop other symbols
    }
    return out;
}
bool word_at(const std::string& s,size_t i,const std::string& w){
    if(s.compare(i,w.size(),w)!=0)return false;
    const bool before=i==0||!std::isalnum(static_cast<unsigned char>(s[i-1]));
    const bool after=i+w.size()>=s.size()||!std::isalnum(static_cast<unsigned char>(s[i+w.size()]));
    return before&&after;
}
}
std::string logo_key(const std::string& name){
    std::string s=fold(name);
    // "co | caracol", "mx: azteca", "us - cnn": a 2-3 letter country prefix.
    {size_t i=0;while(i<s.size()&&s[i]==' ')++i;size_t j=i;while(j<s.size()&&std::isalpha(static_cast<unsigned char>(s[j])))++j;
     size_t k=j;while(k<s.size()&&s[k]==' ')++k;
     if(j-i>=2&&j-i<=3&&k<s.size()&&(s[k]=='|'||s[k]==':'||s[k]=='-'))s.erase(0,k+1);}
    std::string t;int depth=0;
    for(char c:s){if(c=='('||c=='['){++depth;t+=' ';continue;}if(c==')'||c==']'){if(depth)--depth;t+=' ';continue;}if(!depth)t+=c;}
    static const std::vector<std::string> tags={"hd","fhd","uhd","sd","4k","hevc","h265","720p","1080p","backup","alt","latino","latam"};
    std::string out;
    for(size_t i=0;i<t.size();){
        bool skipped=false;
        for(const auto& w:tags)if(word_at(t,i,w)){i+=w.size();skipped=true;break;}
        if(skipped)continue;
        if(std::isalnum(static_cast<unsigned char>(t[i])))out+=t[i];
        ++i;
    }
    return out;
}
std::string channel_logo(const std::string& name){
    static std::unordered_map<std::string,std::string> table;static bool loaded=false;
    if(!loaded){loaded=true;
#ifdef __SWITCH__
        std::ifstream f("romfs:/logos.tsv");
#else
        std::ifstream f("romfs/logos.tsv");
#endif
        std::string line;table.reserve(16384);
        while(std::getline(f,line)){if(line.empty()||line[0]=='#')continue;const auto tab=line.find('\t');if(tab==std::string::npos)continue;table.emplace(line.substr(0,tab),line.substr(tab+1));}
    }
    const auto key=logo_key(name);if(key.size()<2)return "";
    auto it=table.find(key);if(it!=table.end())return it->second;
    // "Caracol TV" vs "Caracol": try without a trailing "tv" / "canal" prefix.
    if(key.size()>4&&key.compare(key.size()-2,2,"tv")==0){it=table.find(key.substr(0,key.size()-2));if(it!=table.end())return it->second;}
    if(key.size()<=10){it=table.find(key+"tv");if(it!=table.end())return it->second;}
    if(key.rfind("canal",0)==0&&key.size()>7){it=table.find(key.substr(5));if(it!=table.end())return it->second;}
    return "";
}
}
