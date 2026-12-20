#include "view.hpp"
#include "logos.hpp"
#include "trace.hpp"
#include "support_info.hpp"
#include "support_qr.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <cmath>
namespace xs {
namespace {
// Colours come from the OQB theme (include/theme.hpp, rules in TEMAS-OQB.md):
// ink = fondo, card = panel, line = linea, accent = acento claro, strong = acento fuerte.
// card_alt: rows and secondary buttons inside a card (panel + 5 % white).
// picked: the chosen card (panel + 10 % strong accent), never accent painted with alpha.
// on_accent: text or icons on an accent fill (fondo + 35 % black).
// white, muted and the status colours do not change with the theme.
SDL_Color ink,card,card_alt,picked,line,accent,strong,on_accent;bool two_accents=false;
constexpr SDL_Color white{242,242,242,255},muted{160,160,160,255},gold{230,185,92,255};
// Section titles and card icons alternate the two accents in themes that have two (Miami).
SDL_Color accent_n(size_t i){return two_accents&&i%2?strong:accent;}
const char* nav[]={"Inicio","TV en vivo","Peliculas","Series","Favoritos","Recientes","Mi lista"};
const char* label(EntryKind kind,const std::string& type){switch(kind){case EntryKind::Channel:return "EN VIVO";case EntryKind::Asset:return type=="0"?"SERIE":"PELICULA";case EntryKind::Episode:return "REPRODUCIR";case EntryKind::VodPage:case EntryKind::SearchPage:return "SIGUIENTE PAGINA";case EntryKind::Category:case EntryKind::VodCategory:return "CATEGORIA";default:return "EXPLORAR";}}
bool detail(const Catalog& c){return !c.entries.empty()&&c.entries[0].kind==EntryKind::Episode&&c.entries[0].group.empty();}
// Recientes and Mi lista: big cards with the cover on the left.
bool wide(const Catalog& c){return !c.entries.empty()&&c.entries[0].group.empty()&&(c.title=="Recientes"||c.title=="Mi lista");}
bool is_home(const Catalog& c){return !c.entries.empty()&&!c.entries[0].group.empty();}
struct Row{std::string title;size_t start,len;};
std::vector<Row> rows_of(const Catalog& c){std::vector<Row> rows;
    for(size_t i=0;i<c.entries.size();++i){if(rows.empty()||c.entries[i].group!=rows.back().title)rows.push_back({c.entries[i].group,i,0});++rows.back().len;}
    return rows;}
bool media_row(const Catalog& c,const Row& r){const auto k=c.entries[r.start].kind;return k==EntryKind::Episode||k==EntryKind::Asset;}
// Grid screens (categories, lists).
constexpr int gap=18,left=34;
// Inicio: full-bleed banner, then rows of 16:9 cards.
constexpr int hero_h=372,art_h=122,small_h=64,card_w=216,hgap=16,hleft=56,row_title=36,
    content_top=72,content_bottom=666,footer_top=676;
// Poster rows: 2:3 covers with the title underneath (7 fit on screen).
constexpr int poster_w=136,poster_h=204,poster_caption=44,media_h=poster_h+poster_caption;
// Grid screens: poster grid (movies and series) and the compact category list.
constexpr int grid_poster_w=140,grid_poster_h=210;
bool poster_grid(const Catalog& c){return !c.entries.empty()&&c.entries[0].kind==EntryKind::Asset&&!wide(c);}
// TV en vivo: channel list on the left, the chosen channel on the right.
constexpr int live_rows=8;
// Series or movie page: every entry is a video of the same title.
bool detail_view(const Catalog& c){
    if(c.entries.empty()||c.title=="Recientes"||c.title=="Favoritos"||c.title=="Mi lista"||c.title=="Inicio")return false;
    bool same=true,seasons=true;
    for(const auto& e:c.entries){if(e.kind!=EntryKind::Episode)return false;same&=e.series_id==c.entries[0].series_id;seasons&=e.season>0;}
    return same||seasons;}
// Seasons of a grouped series page: [first, end) index ranges in order.
std::vector<std::pair<size_t,size_t>> season_ranges(const Catalog& c){std::vector<std::pair<size_t,size_t>> out;
    for(size_t i=0;i<c.entries.size();++i){if(out.empty()||c.entries[i].season!=c.entries[out.back().first].season)out.push_back({i,i+1});else out.back().second=i+1;}
    // Long seasons (One Piece has 1000+ episodes in one): tabs of 100 episodes each.
    std::vector<std::pair<size_t,size_t>> split;
    for(const auto& r:out)for(size_t a=r.first;a<r.second;a+=100)split.push_back({a,std::min(r.second,a+100)});
    if(split.size()==1&&c.entries[0].season==0)split.clear();return split;}
// "Episodio 5 - El faro" -> {"5","El faro"}; anything else keeps its title.
std::pair<std::string,std::string> episode_parts(const std::string& t){
    if(t.rfind("Episodio ",0)==0){const auto dash=t.find(" - ");if(dash!=std::string::npos)return {t.substr(9,dash-9),t.substr(dash+3)};}
    if(t.rfind("Reproducir: ",0)==0)return {"",t.substr(12)};
    return {"",t};}
// Tab label: "Temporada 2", or "1–100" / "T2 · 101–200" when a season is split in blocks.
std::string range_label(const Catalog& c,const std::vector<std::pair<size_t,size_t>>& ranges,size_t k){
    const auto& r=ranges[k];const int season=c.entries[r.first].season;
    const bool split=(k>0&&c.entries[ranges[k-1].first].season==season)||(k+1<ranges.size()&&c.entries[ranges[k+1].first].season==season);
    bool many=false;for(const auto& x:ranges)if(c.entries[x.first].season!=season){many=true;break;}
    if(!split)return "Temporada "+std::to_string(season);
    std::string a=episode_parts(c.entries[r.first].title).first,b=episode_parts(c.entries[r.second-1].title).first;
    if(a.empty()||b.empty()){size_t s0=r.first;while(s0>0&&c.entries[s0-1].season==season)--s0;a=std::to_string(r.first-s0+1);b=std::to_string(r.second-s0);}
    return (many?"T"+std::to_string(season)+" · ":std::string())+a+"–"+b;}
size_t season_count(const Catalog& c){std::vector<int> seen;for(const auto& e:c.entries)if(e.season>0&&std::find(seen.begin(),seen.end(),e.season)==seen.end())seen.push_back(e.season);return seen.size();}
bool live_list(const Catalog& c){return !c.entries.empty()&&c.entries[0].kind==EntryKind::Channel&&!wide(c);}
bool category_grid(const Catalog& c){return !c.entries.empty()&&!wide(c)&&!detail(c)&&c.entries[0].kind!=EntryKind::Asset&&c.entries[0].kind!=EntryKind::Channel;}
// Explorar: big tiles (TV en vivo, Peliculas, Series, Temas, Apoyar, Acerca de).
bool explore_row(const Catalog& c,const Row& r){const auto k=c.entries[r.start].kind;
    return k==EntryKind::LiveSection||k==EntryKind::Section||k==EntryKind::Donation||k==EntryKind::About||k==EntryKind::Themes;}
// Inicio rows: the banner, 2:3 posters, 16:9 "Continua viendo" cards, live channels with
// their logo, the small tiles of "Mas" and plain cards for anything else.
enum RowKind{RK_Hero,RK_Poster,RK_Landscape,RK_Channel,RK_Tile,RK_Small};
constexpr int land_w=216,land_h=122,chan_w=178,chan_h=100,caption_h=48;
RowKind row_kind(const Catalog& c,const Row& r){
    if(r.title=="hero")return RK_Hero;
    const auto k=c.entries[r.start].kind;
    if(k==EntryKind::Channel)return RK_Channel;
    if(r.title=="Continúa viendo")return RK_Landscape;
    if(media_row(c,r))return RK_Poster;
    return explore_row(c,r)?RK_Tile:RK_Small;
}
int row_height(const Catalog& c,const Row& r){
    switch(row_kind(c,r)){
        case RK_Hero:return hero_h;
        case RK_Poster:return row_title+media_h;
        case RK_Landscape:return row_title+land_h+caption_h;
        case RK_Channel:return row_title+chan_h+caption_h;
        case RK_Tile:return row_title+art_h;
        default:return row_title+small_h;
    }
}
std::string plain_title(const Entry& e){std::string t=e.title;if(t.rfind("Reproducir: ",0)==0)t.erase(0,12);return t;}
}
bool View::open(std::string& error){
    trace("view:init");if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)!=0){error=SDL_GetError();return false;}if(TTF_Init()!=0){error=TTF_GetError();return false;}
    window=SDL_CreateWindow("XuperTV NX",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,1280,720,SDL_WINDOW_RESIZABLE);
    if(!window){error=SDL_GetError();return false;}renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED|SDL_RENDERER_PRESENTVSYNC);if(!renderer)renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
    if(!renderer){error=SDL_GetError();return false;}SDL_RenderSetLogicalSize(renderer,1280,720);SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    set_theme(theme_index,oled_on);
    // Type built into the .nro (romfs): Instrument Sans (SemiBold for titles, Medium for text)
    // and JetBrains Mono for links and versions. font.ttf on the SD is the fallback.
#ifdef __SWITCH__
    const char* path="sdmc:/switch/xuperswitch/font.ttf";const std::string fonts="romfs:/fonts/";
#else
    const char* path="font.ttf";const std::string fonts="romfs/fonts/";
#endif
    auto load=[&](const char* file,int size){TTF_Font* f=TTF_OpenFont((fonts+file).c_str(),size);return f?f:TTF_OpenFont(path,size);};
    font=load("InstrumentSans-Medium.ttf",22);small=load("InstrumentSans-Medium.ttf",18);tiny=load("InstrumentSans-Medium.ttf",15);
    heading=load("InstrumentSans-SemiBold.ttf",30);display=load("InstrumentSans-SemiBold.ttf",56);
    large=load("InstrumentSans-SemiBold.ttf",40);title=load("InstrumentSans-SemiBold.ttf",23);mono=load("JetBrainsMono-Regular.ttf",16);
    if(!font||!small||!large||!heading||!display||!tiny||!title||!mono){error=TTF_GetError();return false;}
    int x=hleft+brand_width()+32;for(int i=0;i<tab_count;++i){const int w=text_width(nav[i],small)+28;tabs[i]={x,18,w,36};x+=w+4;}
    images=std::make_unique<Artwork>(renderer);trace("view:ready");return true;
}
void View::set_theme(int index,bool oled){
    const Palette p=palette(index,oled);theme_index=index;oled_on=oled;
    ink=p.bg;card=p.panel;line=p.line;accent=p.accent;strong=p.strong;two_accents=p.two_accents;
    card_alt=mix(card,{255,255,255,255},0.05f);picked=mix(card,strong,0.10f);
    on_accent=mix(ink,{0,0,0,255},0.35f);
    c_accent=accent;c_strong=strong;c_panel=card;c_picked=picked;c_line=line;
}
void View::rect(SDL_Rect r,SDL_Color c){SDL_SetRenderDrawColor(renderer,c.r,c.g,c.b,c.a);SDL_RenderFillRect(renderer,&r);}
void View::round(SDL_Rect r,int radius,SDL_Color c){
    if(r.w<=0||r.h<=0)return;radius=std::max(0,std::min(radius,std::min(r.w,r.h)/2));
    SDL_SetRenderDrawColor(renderer,c.r,c.g,c.b,c.a);
    SDL_Rect body{r.x,r.y+radius,r.w,r.h-2*radius};SDL_RenderFillRect(renderer,&body);
    for(int dy=0;dy<radius;++dy){const double yy=radius-dy-0.5;const int dx=static_cast<int>(radius-std::sqrt(std::max(0.0,radius*radius-yy*yy))+0.5);
        SDL_RenderDrawLine(renderer,r.x+dx,r.y+dy,r.x+r.w-1-dx,r.y+dy);
        SDL_RenderDrawLine(renderer,r.x+dx,r.y+r.h-1-dy,r.x+r.w-1-dx,r.y+r.h-1-dy);}
}
// Focus highlight: a thin accent ring set 3 px away from the card, which is drawn on top afterwards.
void View::glow(SDL_Rect r,int radius){
    round({r.x-6,r.y-6,r.w+12,r.h+12},radius+6,{0,0,0,60});           // soft shadow
    round({r.x-5,r.y-5,r.w+10,r.h+10},radius+5,accent);               // 2 px ring
    round({r.x-3,r.y-3,r.w+6,r.h+6},radius+3,ink);                    // 3 px gap
}
void View::progress_bar(SDL_Rect r,double value,SDL_Color fill){
    round(r,r.h/2,line);if(value<=0)return;
    round({r.x,r.y,std::max(r.h,static_cast<int>(r.w*std::min(1.0,value))),r.h},r.h/2,fill);
}
void View::text(int x,int y,const std::string& value,SDL_Color color,int width,TTF_Font* type,int max_height){
    if(value.empty()||width<=0)return;
    auto* s=TTF_RenderUTF8_Blended_Wrapped(type?type:font,value.c_str(),color,width);if(!s)return;
    auto* t=SDL_CreateTextureFromSurface(renderer,s);SDL_Rect dst{x,y,s->w,s->h};
    if(t){if(max_height>0){SDL_Rect clip{x,y,width,max_height};SDL_RenderSetClipRect(renderer,&clip);}SDL_RenderCopy(renderer,t,nullptr,&dst);SDL_RenderSetClipRect(renderer,nullptr);SDL_DestroyTexture(t);}SDL_FreeSurface(s);
}
// Height of a word-wrapped paragraph, measured with SDL_ttf itself (cached: it renders once).
int View::text_height(const std::string& value,TTF_Font* type,int width){if(!type)type=font;if(value.empty()||!type)return 0;
    static std::map<std::string,int> heights;std::string key=std::to_string(reinterpret_cast<uintptr_t>(type))+"|"+std::to_string(width)+"|"+value;
    const auto found=heights.find(key);if(found!=heights.end())return found->second;
    int h=TTF_FontLineSkip(type);if(SDL_Surface* s=TTF_RenderUTF8_Blended_Wrapped(type,value.c_str(),{255,255,255,255},static_cast<Uint32>(width))){h=s->h;SDL_FreeSurface(s);}
    if(heights.size()>256)heights.clear();heights.emplace(std::move(key),h);return h;}
int View::text_width(const std::string& value,TTF_Font* type){int w=0,h=0;if(TTF_SizeUTF8(type?type:font,value.c_str(),&w,&h)!=0)return 0;return w;}
void View::background(){SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);rect({0,0,1280,720},ink);} // the player leaves blending off
// Logo: strong rounded square with an X, then "XuperTV" and "NX" in accent.
int View::brand_width(bool big){return (big?56:34)+12+text_width("XuperTV NX",big?large:title);}
void View::brand(int x,int y,bool big){
    TTF_Font* type=big?large:title;TTF_Font* mark=big?large:title;const int n=big?56:34;
    round({x,y,n,n},n/4,strong);
    text(x+(n-text_width("X",mark))/2,y+(n-TTF_FontHeight(mark))/2,"X",on_accent,n,mark);
    const int ty=y+(n-TTF_FontHeight(type))/2;
    text(x+n+12,ty,"XuperTV",white,600,type);text(x+n+12+text_width("XuperTV ",type),ty,"NX",accent,200,type);
}
// A controller button: a white circle with its letter, or a pill for longer names (L / R, R3).
int View::glyph(int x,int y,const char* key){
    const int tw=text_width(key,tiny),w=std::max(22,tw+14);
    round({x,y,w,22},11,white);text(x+(w-tw)/2,y+(22-TTF_FontHeight(tiny))/2,key,ink,w,tiny);return w;
}
void View::splash(const std::string& status){
    background();
    const int bw=brand_width(true);brand(640-bw/2,214,true);
    text(640-text_width("Tu entretenimiento, en un solo lugar.",font)/2,300,"Tu entretenimiento, en un solo lugar.",muted,700,font);
    round({440,366,400,6},3,line);const int p=static_cast<int>((SDL_GetTicks()/4)%300);round({440+p,366,100,6},3,strong);round({440+p+70,366,30,6},3,accent);
    text(640-std::min(700,text_width(status,font))/2,392,status,white,700,font,80);
    const std::string version=std::string(app_version)+"  |  Nintendo Switch homebrew";
    text(640-text_width(version,mono)/2,676,version,muted,700,mono);
    SDL_RenderPresent(renderer);
}
// overlay: on Inicio the bar fades over the banner instead of sitting on a solid strip.
void View::top_bar(bool overlay){
    if(overlay){for(int y=0;y<100;++y){SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(230-y*230/100));SDL_RenderDrawLine(renderer,0,y,1279,y);}}
    else{rect({0,0,1280,72},ink);rect({0,72,1280,1},line);}
    brand(hleft,19);
    for(int i=0;i<tab_count;++i){const SDL_Rect r=tabs[i];const bool active=active_nav==i,focus=nav_focus==i;
        if(focus)round(r,r.h/2,accent);else if(active)round(r,r.h/2,card_alt);
        text(r.x+14,r.y+(r.h-TTF_FontHeight(small))/2,nav[i],focus?on_accent:active?white:muted,r.w,small,30);
        if(active&&!focus)round({r.x+r.w/2-9,r.y+r.h-3,18,3},1,accent);
        hits.push_back({r,-2-i});}
    const int gx=1280-hleft-text_width("Buscar",small)-30;glyph(gx,25,"X");text(gx+30,24,"Buscar",muted,120,small);
}
// One line: controller hints on the left, the current status on the right.
void View::footer(const std::string& status,std::initializer_list<std::pair<const char*,const char*>> hints){
    rect({0,footer_top,1280,720-footer_top},ink);rect({0,footer_top,1280,1},line);
    int x=hleft;const int y=footer_top+11;
    for(const auto& h:hints){x+=glyph(x,y,h.first)+8;text(x,y+(22-TTF_FontHeight(tiny))/2,h.second,muted,200,tiny);x+=text_width(h.second,tiny)+22;}
    const int room=1280-hleft-x-12;if(room<=40||status.empty())return;
    const int w=std::min(room,text_width(status,tiny));
    text(1280-hleft-w,y+(22-TTF_FontHeight(tiny))/2,status,muted,room,tiny,TTF_FontHeight(tiny)+2);
}
int View::columns(const Catalog& c)const{
    if(wide(c))return 3;
    if(poster_grid(c))return 7;
    if(live_list(c)||detail_view(c))return 1;
    if(category_grid(c))return 4;
    return 3;
}
bool View::detail_page(const Catalog& c)const{return detail_view(c);}
int View::page_size(const Catalog& c)const{const int col=columns(c);return detail_view(c)?(c.entries.size()>100?100:6):live_list(c)?live_rows:category_grid(c)?16:col*(col==4?3:2);}
long View::move(const Catalog& c,size_t selected,int dx,int dy)const{
    if(c.entries.empty())return dy<0?-1:0;
    if(is_home(c)){
        const auto rows=rows_of(c);size_t r=0;while(r+1<rows.size()&&selected>=rows[r+1].start)++r;
        const size_t offset=selected-rows[r].start;
        if(dy<0){if(r==0)return -1;const auto& t=rows[r-1];return static_cast<long>(t.start+std::min(offset,t.len-1));}
        if(dy>0){if(r+1>=rows.size())return static_cast<long>(selected);const auto& t=rows[r+1];return static_cast<long>(t.start+std::min(offset,t.len-1));}
        if(dx<0)return static_cast<long>(offset>0?selected-1:selected);
        if(dx>0)return static_cast<long>(offset+1<rows[r].len?selected+1:selected);
        return static_cast<long>(selected);
    }
    const size_t cols=static_cast<size_t>(columns(c)),n=c.entries.size();
    if(dx&&detail_view(c)){const auto ranges=season_ranges(c);if(ranges.size()>1){size_t at=0;for(size_t k=0;k<ranges.size();++k)if(selected>=ranges[k].first&&selected<ranges[k].second)at=k;
        const long to=static_cast<long>(at)+dx;if(to<0||to>=static_cast<long>(ranges.size()))return static_cast<long>(selected);
        const auto& r=ranges[static_cast<size_t>(to)];for(size_t i=r.first;i<r.second;++i)if(c.entries[i].progress<0.97)return static_cast<long>(i);return static_cast<long>(r.first);}}
    if(dy<0)return selected<cols?-1:static_cast<long>(selected-cols);
    if(dy>0){if(selected/cols==(n-1)/cols)return static_cast<long>(selected);return static_cast<long>(std::min(selected+cols,n-1));}
    if(dx<0)return static_cast<long>(selected>0?selected-1:0);
    if(dx>0)return static_cast<long>(std::min(selected+1,n-1));
    return static_cast<long>(selected);
}
bool View::image(const std::string& url,const std::string& key,SDL_Rect bounds,bool cover){
    auto* t=images?images->get(url,key):nullptr;if(!t)return false;int w=0,h=0;SDL_QueryTexture(t,nullptr,nullptr,&w,&h);if(!w||!h)return false;
    if(cover){
        const double scale=std::max(static_cast<double>(bounds.w)/w,static_cast<double>(bounds.h)/h);
        const int sw=static_cast<int>(bounds.w/scale),sh=static_cast<int>(bounds.h/scale);
        SDL_Rect src{(w-sw)/2,(h-sh)/3,sw,sh};SDL_RenderCopy(renderer,t,&src,&bounds);return true;
    }
    const double scale=std::min(static_cast<double>(bounds.w)/w,static_cast<double>(bounds.h)/h);SDL_Rect dst{bounds.x+(bounds.w-int(w*scale))/2,bounds.y+(bounds.h-int(h*scale))/2,int(w*scale),int(h*scale)};SDL_RenderCopy(renderer,t,nullptr,&dst);return true;
}
// Portrait slot. Uses the title's first vertical picture; when every picture it has is landscape,
// shows the whole one (no crop) over a darkened fill of itself.
bool View::poster_image(const Entry& e,SDL_Rect r){
    if(!images||e.artwork_cache.empty())return false;
    SDL_Texture* t=images->get(e.artwork,e.artwork_cache);if(!t)return false;int w=0,h=0;SDL_QueryTexture(t,nullptr,nullptr,&w,&h);if(!w||!h)return false;
    auto tall=[](int a,int b){return b*100>=a*115;};
    if(!tall(w,h))for(const auto& alt:e.artwork_alts){SDL_Texture* u=images->get(alt,artwork_key(alt));int aw=0,ah=0;
        if(u){SDL_QueryTexture(u,nullptr,nullptr,&aw,&ah);if(aw&&tall(aw,ah)){t=u;w=aw;h=ah;break;}}}
    if(tall(w,h)||r.w>r.h){const double sc=std::max(double(r.w)/w,double(r.h)/h);const int sw=int(r.w/sc),sh=int(r.h/sc);
        SDL_Rect src{(w-sw)/2,(h-sh)/3,sw,sh};SDL_RenderCopy(renderer,t,&src,&r);return true;}
    const double sc=std::max(double(r.w)/w,double(r.h)/h);const int sw=int(r.w/sc),sh=int(r.h/sc);SDL_Rect src{(w-sw)/2,(h-sh)/2,sw,sh};
    SDL_SetTextureColorMod(t,70,70,70);SDL_RenderCopy(renderer,t,&src,&r);SDL_SetTextureColorMod(t,255,255,255);
    const double fit=std::min(double(r.w)/w,double(r.h)/h);SDL_Rect dst{r.x+(r.w-int(w*fit))/2,r.y+(r.h-int(h*fit))/2,int(w*fit),int(h*fit)};
    SDL_RenderCopy(renderer,t,nullptr,&dst);return true;}
// Inicio banner. Featured title (an Asset from the service, with TMDB pictures when there is
// a key): a wide backdrop fades into the background; a portrait poster stands on the right.
// Without featured titles it shows the last thing watched, with Continuar / Episodios.
void View::draw_hero(const Catalog& c,size_t start,size_t len,size_t selected,int top,bool content){
    const Entry& e=c.entries[start];const bool featured=e.kind==EntryKind::Asset;const SDL_Rect art{460,top,820,hero_h};
    SDL_Texture* tex=(!e.artwork_cache.empty()&&images)?images->get(e.artwork,e.artwork_cache):nullptr;int tw=0,th=0;if(tex)SDL_QueryTexture(tex,nullptr,nullptr,&tw,&th);
    if(tex&&tw>=th)image(e.artwork,e.artwork_cache,art,true);
    else{
        rect(art,mix(ink,card,0.7f));fill_circle(1010,top+170,210,mix(card,accent,0.10f));
        if(tex){const int ph=hero_h-96,pw=ph*2/3;const SDL_Rect pr{1280-hleft-pw-30,top+66,pw,ph};
            round({pr.x+8,pr.y+12,pr.w,pr.h},12,{0,0,0,110});image(e.artwork,e.artwork_cache,pr,true);}
        else for(int k=0;k<3;++k)round({900+k*24,top+262+k*18,190-k*50,4},2,{strong.r,strong.g,strong.b,static_cast<Uint8>(170-k*45)});
    }
    for(int x=0;x<560;++x){SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(255-x*255/560));SDL_RenderDrawLine(renderer,art.x+x,top,art.x+x,top+hero_h-1);}
    for(int y=0;y<110;++y){SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(y*255/110));SDL_RenderDrawLine(renderer,art.x,top+hero_h-110+y,1279,top+hero_h-110+y);}
    int below=0;const bool started=e.progress>0;
    if(featured){
        text(hleft,top+90,std::string("DESTACADO · ")+(e.program_type=="0"?"SERIE":"PELÍCULA"),accent,600,tiny);
        text(hleft,top+112,e.display_title.empty()?e.title:e.display_title,white,640,display,TTF_FontHeight(display)+4);
        if(!e.badge.empty())text(hleft,top+184,e.badge,muted,600,small,24);
        if(!e.description.empty())text(hleft,top+212,e.description,mix(white,muted,0.3f),560,small,TTF_FontHeight(small)*2+2);
        below=top+236;
    }else{
        const char* kind=e.series_id.empty()?"PELÍCULA":"SERIE";const int kw=text_width(kind,tiny)+16;
        round({hleft,top+96,kw,22},4,strong);text(hleft+8,top+96+(22-TTF_FontHeight(tiny))/2,kind,on_accent,kw,tiny);
        text(hleft+kw+10,top+96+(22-TTF_FontHeight(tiny))/2,started?"CONTINÚA VIENDO":"VISTO RECIENTEMENTE",muted,400,tiny);
        text(hleft,top+124,e.show.empty()?plain_title(e):e.show,white,640,display,TTF_FontHeight(display)+4);
        below=e.show.empty()?top+212:top+244; // movies have no episode line
        if(!e.show.empty())text(hleft,top+202,plain_title(e),white,640,font,30);
        if(started){progress_bar({hleft,below,200,5},e.progress,strong);text(hleft+216,below-8,e.badge,muted,180,small,24);}
    }
    int bx=hleft;
    for(size_t k=0;k<len;++k){const Entry& b=c.entries[start+k];const bool chosen=content&&selected==start+k;
        const bool primary=b.query!="open_series";const std::string caption=primary?(started?"Continuar":"Ver ahora"):"Episodios";
        const int icon=primary?24:0;const SDL_Rect btn{bx,below+32,text_width(caption,font)+48+icon,52};
        if(chosen)glow(btn,12);
        round(btn,12,primary?strong:chosen?picked:card_alt);
        if(primary){const int px=btn.x+22,cy=btn.y+26;SDL_SetRenderDrawColor(renderer,on_accent.r,on_accent.g,on_accent.b,255); // play triangle
            for(int col=0;col<15;++col){const int half=(15-col)*9/15;SDL_RenderDrawLine(renderer,px+col,cy-half,px+col,cy+half);}}
        text(btn.x+24+icon,btn.y+(52-TTF_FontHeight(font))/2,caption,primary?on_accent:white,btn.w,font,30);
        hits.push_back({btn,static_cast<int>(start+k)});bx+=btn.w+12;}
    if(featured){const int gw=glyph(bx+8,below+46,"R3");text(bx+8+gw+8,below+46+(22-TTF_FontHeight(small))/2,"Mi lista",muted,200,small);
        if(hero_count>1)for(int i=0;i<hero_count;++i){const bool on=i==hero_index%hero_count;round({hleft+i*16+(on?0:0)+(i>hero_index%hero_count?14:0),below+100,on?22:8,8},4,on?accent:mix(ink,white,0.3f));}}
}
void View::fill_circle(int cx,int cy,int r,SDL_Color color){round({cx-r,cy-r,2*r,2*r},r,color);}
// ---- Category cards: a genre icon on a coloured gradient, a country flag, a big year, or a clean card ----
namespace {
// What a category card shows: a Lucide icon (romfs/icons) on a colour, a country flag or a big year.
struct CategoryLook{std::string icon;SDL_Color tint{0,0,0,0};std::string flag,year;};
CategoryLook category_look(const std::string& name){
    const std::string k=logo_key(name);CategoryLook look;
    auto has=[&](std::initializer_list<const char*> words){for(const char* w:words)if(k.find(w)!=std::string::npos)return true;return false;};
    auto set=[&](const char* icon,SDL_Color tint){look.icon=icon;look.tint=tint;};
    // Streaming services: a play-screen icon on the service's own colour.
    static const struct{const char* word;SDL_Color tint;} services[]={{"netflix",{176,18,28,255}},{"hbo",{92,44,196,255}},{"prime",{18,104,176,255}},
        {"amazon",{18,104,176,255}},{"disney",{22,58,170,255}},{"appletv",{88,90,100,255}},{"apple",{88,90,100,255}},{"hulu",{22,140,84,255}},{"paramount",{22,84,200,255}},
        {"starplus",{150,40,120,255}},{"vix",{214,90,24,255}},{"peacock",{60,60,70,255}},{"crunchyroll",{230,110,30,255}},{"plutotv",{60,40,140,255}},{"hbomax",{40,60,190,255}}};
    for(const auto& sv:services)if(k.find(sv.word)!=std::string::npos){set("tv-minimal-play",sv.tint);return look;}
    // Countries (a "Mexico deportes" category still reads as Mexico).
    static const std::pair<const char*,const char*> countries[]={{"colombia","co"},{"mexico","mx"},{"venezuela","ve"},{"peru","pe"},{"argentina","ar"},{"chile","cl"},
        {"ecuador","ec"},{"bolivia","bo"},{"paraguay","py"},{"uruguay","uy"},{"costarica","cr"},{"panama","pa"},{"guatemala","gt"},{"honduras","hn"},{"elsalvador","sv"},
        {"nicaragua","ni"},{"dominicana","do"},{"cuba","cu"},{"puertorico","pr"},{"espana","es"},{"estadosunidos","us"},{"usa","us"},{"brasil","br"},{"portugal","pt"},
        {"canada","ca"},{"francia","fr"},{"italia","it"},{"alemania","de"},{"reinounido","gb"},{"japon","jp"},{"corea","kr"},{"china","cn"},{"india","in"},{"turquia","tr"}};
    for(const auto& [word,code]:countries)if(k.find(word)!=std::string::npos){look.flag=std::string("https://flagcdn.com/w160/")+code+".png";return look;}
    for(size_t i=0;i+4<=k.size();++i)if((k.compare(i,2,"19")==0||k.compare(i,2,"20")==0)&&std::isdigit(static_cast<unsigned char>(k[i+2]))&&std::isdigit(static_cast<unsigned char>(k[i+3]))
        &&(i+4==k.size()||!std::isdigit(static_cast<unsigned char>(k[i+4])))&&(i==0||!std::isdigit(static_cast<unsigned char>(k[i-1])))){look.year=k.substr(i+2,2);return look;}
    // Genres, most specific first.
    if(has({"terror","horror","miedo","zombi"}))set("ghost",{112,36,58,255});
    else if(has({"cienciaficcion","scifi","sciencefiction","espacial"}))set("rocket",{36,86,170,255});
    else if(has({"fantas","magia"}))set("wand-sparkles",{116,64,184,255});
    else if(has({"crimen","crime","policia","policiaco","mafia","gangster"}))set("fingerprint-pattern",{64,70,112,255});
    else if(has({"misterio","mystery","detective"}))set("search",{58,72,128,255});
    else if(has({"suspens","thriller","intriga"}))set("eye",{84,58,124,255});
    else if(has({"accion","action","artesmarciales"}))set("swords",{186,68,36,255});
    else if(has({"aventura","adventure"}))set("compass",{34,124,106,255});
    else if(has({"guerra","belic","militar"}))set("shield",{96,100,60,255});
    else if(has({"historia","histor","biograf","epoca"}))set("landmark",{128,96,56,255});
    else if(has({"anima","anime","caricatura","cartoon","dibujo"}))set("palette",{196,84,138,255});
    else if(has({"infantil","kids","nino","bebe","preescolar"}))set("blocks",{216,124,36,255});
    else if(has({"familia","family"}))set("users",{196,116,48,255});
    else if(has({"comedia","comedy","humor"}))set("party-popper",{196,150,36,255});
    else if(has({"romance","romant","amor","love"}))set("heart",{190,56,104,255});
    else if(has({"telenovela","novela","dorama","kdrama"}))set("heart",{150,64,128,255});
    else if(has({"drama"}))set("drama",{140,56,78,255});
    else if(has({"musical","music","musica","concierto","karaoke","videoclip"}))set("headphones",{120,62,192,255});
    else if(has({"radio"}))set("radio",{110,70,170,255});
    else if(has({"deport","futbol","sport","liga","espn","nba","nfl","ufc","boxeo","tenis","beisbol"}))set("trophy",{40,134,80,255});
    else if(has({"noticia","news","informa","politic"}))set("newspaper",{170,48,48,255});
    else if(has({"document","ciencia","science","cultura","viaje","travel"}))set("earth",{36,122,146,255});
    else if(has({"naturaleza","nature","animal","mascota"}))set("paw-print",{56,128,64,255});
    else if(has({"religio","cristian","catolic","iglesia","evangel"}))set("church",{116,96,68,255});
    else if(has({"cocina","cook","gastronom","chef"}))set("chef-hat",{186,104,44,255});
    else if(has({"educa","escuela","aprende"}))set("graduation-cap",{54,104,166,255});
    else if(has({"reality","talkshow","entrevista","podcast"}))set("mic-vocal",{170,80,120,255});
    else if(has({"entreten","variedad","show","espectaculo"}))set("sparkles",{182,140,40,255});
    else if(has({"premi","oscar","award","clasico","classic"}))set("award",{186,146,40,255});
    else if(has({"popular","top","tendencia","masvisto","destacad","recomend","trending"}))set("flame",{204,86,36,255});
    else if(has({"estreno","nuevo","novedad","reciente"}))set("star",{56,92,196,255});
    else if(has({"trailer","proximamente","pronto"}))set("clapperboard",{84,84,150,255});
    else if(k=="all"||has({"todo","todas","todos"}))set("layout-grid",{70,90,110,255});
    else if(has({"serie","temporada"}))set("tv-minimal",{36,134,124,255});
    else if(has({"pelicula","cine","movie","film","teatral"}))set("film",{66,76,160,255});
    return look;
}
}
void View::draw_category(const Entry& e,SDL_Rect cr,bool chosen){
    CategoryLook look=category_look(e.title);const int w=cr.w,h=cr.h;
    const size_t covers=std::min<size_t>(3,e.previews.size()/2);
    if(covers&&look.icon.empty()){look.tint=mix(card,accent,0.5f);look.flag.clear();look.year.clear();}
    if(chosen)glow(cr,12);
    round(cr,12,chosen?picked:card);
    if(!look.icon.empty()||covers){ // vertical gradient of the genre colour, clipped to the rounded card
        const SDL_Color base=chosen?picked:card;
        for(int y=0;y<h;++y){const int rr=12;const double dy=y<rr?rr-y-0.5:y>=h-rr?y-(h-rr)+0.5:0;
            const int inset=dy>0?rr-static_cast<int>(std::sqrt(std::max(0.0,rr*rr-dy*dy))):0;const SDL_Color col=mix(base,look.tint,0.62f-0.5f*static_cast<float>(y)/static_cast<float>(h));
            SDL_SetRenderDrawColor(renderer,col.r,col.g,col.b,255);SDL_RenderDrawLine(renderer,cr.x+inset,cr.y+y,cr.x+w-1-inset,cr.y+y);}
        if(covers){ // a fan of real covers from the category, front one on the right
            const int ph=h-28,pw=ph*2/3,step=pw*2/5;
            for(size_t k=0;k<covers;++k){const int back=static_cast<int>(covers-1-k);
                const SDL_Rect r{cr.x+w-14-pw-back*step,cr.y+14+back*5,pw,ph-back*10};
                round({r.x+4,r.y+5,r.w,r.h},6,{0,0,0,120});round(r,6,card_alt);
                image(e.previews[k*2],e.previews[k*2+1],r,true);
                if(back)rect(r,{0,0,0,static_cast<Uint8>(60*back)});}
        }else{const std::string url="romfs:/icons/"+look.icon+".png";image(url,artwork_key(url),{cr.x+w-68,cr.y+14,52,52},false);}
    }else if(!look.flag.empty()){
        const SDL_Rect f{cr.x+w-96,cr.y+14,80,52};round({f.x-1,f.y+3,f.w+2,f.h},6,{0,0,0,90});
        if(!image(look.flag,artwork_key(look.flag),f,true))round(f,6,card_alt);
    }else if(!look.year.empty()){
        const SDL_Color ghost=mix(chosen?picked:card,accent,0.5f);text(cr.x+w-16-text_width(look.year,display),cr.y+2,look.year,ghost,200,display);
    }else{ // anything else: a clean card with a short accent line
        rect({cr.x+18,cr.y+20,28,3},chosen?accent:mix(card,accent,0.55f));
    }
    const std::string name=e.display_title.empty()?e.title:e.display_title;
    const int text_w=covers?w-36-(((h-28)*2/3)+static_cast<int>(covers-1)*((h-28)*2/3*2/5))-6:w-36;
    const int name_h=std::min(2*TTF_FontLineSkip(title),text_height(name,title,text_w));
    const int ty=cr.y+h-(e.badge.empty()?18:38)-name_h;
    text(cr.x+18,ty,name,white,text_w,title,2*TTF_FontLineSkip(title));
    if(!e.badge.empty())text(cr.x+18,cr.y+h-32,e.badge,chosen?white:mix(white,muted,0.4f),text_w,tiny,TTF_FontHeight(tiny)+2);
}
// Poster card: 2:3 cover, progress on its bottom edge, title (and badge) underneath.
// The focused poster grows 6 % around its centre and gets the thin ring.
void View::draw_poster(const Entry& e,SDL_Rect r,bool chosen,bool badge){
    const std::string name=e.display_title.empty()?plain_title(e):e.display_title;
    const int caption_y=r.y+r.h+(chosen?14:9);
    if(chosen){const int dx=r.w*3/100,dy=r.h*3/100;r={r.x-dx,r.y-dy,r.w+2*dx,r.h+2*dy};glow(r,10);}
    round(r,10,card_alt);
    if(!poster_image(e,r)){ // still loading: a quiet placeholder with the name
        round({r.x+12,r.y+r.h-26,r.w-24,6},3,mix(card_alt,white,0.10f));round({r.x+12,r.y+r.h-40,(r.w-24)*3/5,6},3,mix(card_alt,white,0.16f));
        text(r.x+12,r.y+14,e.show.empty()?name:e.show,mix(card_alt,white,0.55f),r.w-24,small,TTF_FontHeight(small)*4);}
    if(e.progress>=0){rect({r.x,r.y+r.h-4,r.w,4},{0,0,0,150});rect({r.x,r.y+r.h-4,static_cast<int>(r.w*std::min(1.0,e.progress)),4},strong);}
    if(e.season_ids.size()>1){const std::string seasons=std::to_string(e.season_ids.size())+" temporadas";const int pw=text_width(seasons,tiny)+16;
        round({r.x+8,r.y+8,pw,24},12,{0,0,0,190});text(r.x+16,r.y+8+(24-TTF_FontHeight(tiny))/2,seasons,white,pw,tiny);}
    text(r.x+(chosen?r.w*3/100:0),caption_y,name,chosen?white:mix(white,muted,0.35f),r.w-(chosen?r.w*6/100:0),small,TTF_FontHeight(small)+2);
    if(badge&&!e.badge.empty())text(r.x+(chosen?r.w*3/100:0),caption_y+22,e.badge,chosen?accent:muted,r.w,tiny,TTF_FontHeight(tiny)+2);
}
// Explorar tile: a panel card with a drawn icon in the accent, the section name and a hint.
void View::draw_tile(const Entry& e,SDL_Rect t,bool chosen,size_t index){
    const SDL_Color bg=chosen?picked:card,fg=accent_n(index);const char* hint="";
    const bool series=e.kind==EntryKind::Section&&e.program_type=="0";
    switch(e.kind){
        case EntryKind::LiveSection:hint="Canales en directo";break;
        case EntryKind::Section:hint=series?"Temporadas y episodios":"Todo el catálogo";break;
        case EntryKind::Donation:hint="Invítanos un café";break;
        case EntryKind::Themes:hint="Colores de la app";break;
        default:hint="Versión y créditos";break;}
    round(t,14,line);round({t.x+1,t.y+1,t.w-2,t.h-2},13,bg);
    fill_circle(t.x+t.w-46,t.y+42,30,mix(bg,fg,0.08f)); // inside the card, so the border stays whole
    const int ix=t.x+18,iy=t.y+18; // icon box 40x32
    if(e.kind==EntryKind::LiveSection){ // TV with antenna
        round({ix,iy+6,40,28},6,fg);round({ix+4,iy+10,32,20},4,bg);
        SDL_SetRenderDrawColor(renderer,fg.r,fg.g,fg.b,255);
        for(int k=-1;k<=1;++k){SDL_RenderDrawLine(renderer,ix+20+k,iy+6,ix+12+k,iy-2);SDL_RenderDrawLine(renderer,ix+20+k,iy+6,ix+28+k,iy-2);}
    }else if(e.kind==EntryKind::Section&&!series){ // film strip
        round({ix,iy+2,40,30},4,fg);
        for(int k=0;k<4;++k){rect({ix+4+k*9,iy+5,5,4},bg);rect({ix+4+k*9,iy+25,5,4},bg);}
        rect({ix+4,iy+12,32,10},bg);
    }else if(series){ // stacked episodes
        round({ix+10,iy,30,20},4,mix(bg,fg,0.45f));round({ix+5,iy+6,30,20},4,mix(bg,fg,0.7f));round({ix,iy+12,30,20},4,fg);
    }else if(e.kind==EntryKind::Donation){ // coffee cup
        round({ix+2,iy+10,28,22},6,fg);rect({ix+2,iy+10,28,8},fg);
        fill_circle(ix+32,iy+20,7,fg);fill_circle(ix+32,iy+20,3,bg);
        for(int k=0;k<3;++k)rect({ix+8+k*8,iy+1+(k%2)*2,3,6},fg);
    }else if(e.kind==EntryKind::Themes){ // four swatches
        round({ix,iy+2,18,14},4,fg);round({ix+22,iy+2,18,14},4,mix(bg,fg,0.6f));
        round({ix,iy+20,18,14},4,mix(bg,fg,0.35f));round({ix+22,iy+20,18,14},4,line);
    }else{ // info
        fill_circle(ix+16,iy+16,16,fg);rect({ix+14,iy+14,4,11},bg);rect({ix+14,iy+7,4,4},bg);
    }
    text(t.x+18,t.y+t.h-54,e.title,white,t.w-36,font,TTF_FontHeight(font)+2);
    text(t.x+18,t.y+t.h-28,hint,muted,t.w-36,tiny,TTF_FontHeight(tiny)+2);
}
void View::draw_home(const Catalog& c,size_t selected){
    const auto rows=rows_of(c);const bool content=nav_focus<0;
    size_t current=0;while(current+1<rows.size()&&selected>=rows[current+1].start)++current;
    // Scroll vertically so the row with the selection is always fully visible.
    std::vector<int> tops;int y=!rows.empty()&&rows[0].title=="hero"?0:content_top+24;
    for(const auto& r:rows){tops.push_back(y);y+=row_height(c,r)+(r.title=="hero"?12:24);}
    const int shift=std::max(0,tops[current]+row_height(c,rows[current])-content_bottom);
    for(size_t ri=0;ri<rows.size();++ri){const Row& r=rows[ri];const int top=tops[ri]-shift,h=row_height(c,r);const RowKind kind=row_kind(c,r);
        if(kind==RK_Hero){if(top+h>content_top)draw_hero(c,r.start,r.len,selected,top,content);continue;}
        if(top<content_top-4||top+h>content_bottom+8)continue;
        if(kind==RK_Channel){fill_circle(hleft+4,top+13,4,{240,54,76,255});text(hleft+16,top,r.title,white,600,title,30);}
        else text(hleft,top,r.title,white,600,title,30);
        const int cy=top+row_title;
        const int w=kind==RK_Poster?poster_w:kind==RK_Landscape?land_w:kind==RK_Channel?chan_w:card_w;
        const int art=kind==RK_Poster?poster_h:kind==RK_Landscape?land_h:kind==RK_Channel?chan_h:kind==RK_Tile?art_h:small_h;
        const int step=w+hgap;const size_t per=static_cast<size_t>((1280-2*hleft+hgap)/step);
        const size_t focus=ri==current?selected-r.start:0;const size_t first=focus<per?0:focus-per+1;
        const int mid=cy+art/2-TTF_FontHeight(font)/2;
        if(first>0)text(hleft-30,mid,"<",muted,20,font);
        if(first+per<r.len)text(hleft+static_cast<int>(per)*step,mid,">",muted,20,font);
        // The focused card can grow, so it is drawn last to keep its ring on top.
        long focused=-1;
        for(size_t k=first;k<r.len&&k<first+per;++k){const int x=hleft+static_cast<int>(k-first)*step;
            hits.push_back({{x,cy,w,art+(kind==RK_Tile||kind==RK_Small?0:caption_h-4)},static_cast<int>(r.start+k)});
            if(content&&selected==r.start+k){focused=static_cast<long>(k);continue;}
            draw_card(kind,c.entries[r.start+k],{x,cy,w,art},false,k);}
        if(focused>=0){const size_t k=static_cast<size_t>(focused);draw_card(kind,c.entries[r.start+k],{hleft+static_cast<int>(k-first)*step,cy,w,art},true,k);}
    }
}
void View::draw_card(int kind,const Entry& e,SDL_Rect r,bool chosen,size_t index){
    const SDL_Color caption=chosen?white:mix(white,muted,0.35f);
    switch(kind){
    case RK_Poster:draw_poster(e,r,chosen,true);return;
    case RK_Tile:if(chosen)glow(r,14);draw_tile(e,r,chosen,index);return;
    case RK_Landscape:{
        const std::string name=e.display_title.empty()?plain_title(e):e.display_title;
        if(chosen)glow(r,10);round(r,10,card_alt);
        if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,r,true))
            text(r.x+14,r.y+14,e.show.empty()?name:e.show,mix(card_alt,white,0.6f),r.w-28,heading,TTF_FontHeight(heading)*2+4);
        if(e.progress>=0){rect({r.x,r.y+r.h-4,r.w,4},{0,0,0,150});rect({r.x,r.y+r.h-4,static_cast<int>(r.w*std::min(1.0,e.progress)),4},strong);}
        text(r.x,r.y+r.h+8,name,caption,r.w,small,TTF_FontHeight(small)+2);
        text(r.x,r.y+r.h+30,e.badge,chosen?accent:muted,r.w,tiny,TTF_FontHeight(tiny)+2);
        return;}
    case RK_Channel:{
        if(chosen)glow(r,10);
        round(r,10,line);round({r.x+1,r.y+1,r.w-2,r.h-2},9,chosen?picked:card);
        const SDL_Rect logo{r.x+26,r.y+26,r.w-52,r.h-40};
        if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,logo,false)){
            std::string initials;for(size_t i=0;i<e.title.size()&&initials.size()<3;++i)if(i==0||e.title[i-1]==' ')if(std::isalnum(static_cast<unsigned char>(e.title[i])))initials+=static_cast<char>(std::toupper(static_cast<unsigned char>(e.title[i])));
            text(r.x+(r.w-text_width(initials,heading))/2,r.y+(r.h-TTF_FontHeight(heading))/2+6,initials,mix(card,white,0.5f),r.w,heading);}
        fill_circle(r.x+14,r.y+14,4,{240,54,76,255});text(r.x+24,r.y+14-TTF_FontHeight(tiny)/2,"EN VIVO",white,80,tiny);
        text(r.x,r.y+r.h+8,e.title,caption,r.w,small,TTF_FontHeight(small)+2);
        if(!e.badge.empty())text(r.x,r.y+r.h+30,e.badge,muted,r.w,tiny,TTF_FontHeight(tiny)+2);
        return;}
    default:
        if(chosen)glow(r,12);
        round(r,12,chosen?picked:card);
        text(r.x+16,r.y+(r.h-TTF_FontHeight(font))/2,e.title,white,r.w-32,font,TTF_FontHeight(font)+2);
    }
}
// Series / movie page: backdrop, title, data and buttons on the left; episodes on the right.
void View::draw_detail(const Catalog& c,size_t selected){
    const bool movie=c.entries.size()==1&&c.entries[0].series_id.empty();
    const size_t sel=std::min(selected,c.entries.size()-1);const bool content=nav_focus<0;
    // Background: TMDB backdrop across the screen, else the poster faded on the left.
    const bool wide=!c.backdrop_cache.empty()&&image(c.backdrop,c.backdrop_cache,{0,0,1280,720},true);
    if(!wide&&!c.artwork_cache.empty())image(c.artwork,c.artwork_cache,{0,0,700,720},true);
    rect({0,0,1280,720},{ink.r,ink.g,ink.b,static_cast<Uint8>(wide?150:200)});
    for(int x=0;x<720;++x){SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(std::max(0,235-x*235/720)));SDL_RenderDrawLine(renderer,x,0,x,719);}
    for(int y=0;y<160;++y){SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,static_cast<Uint8>(y*255/160));SDL_RenderDrawLine(renderer,0,560+y,1279,560+y);}
    // Left column.
    const int lx=hleft,lw=movie?620:540;int y=100;
    const auto ranges=season_ranges(c);size_t season_at=0;for(size_t k=0;k<ranges.size();++k)if(sel>=ranges[k].first&&sel<ranges[k].second)season_at=k;
    const size_t s0=ranges.empty()?0:ranges[season_at].first,s1=ranges.empty()?c.entries.size():ranges[season_at].second;
    size_t watched=0;for(size_t i=s0;i<s1;++i)if(c.entries[i].progress>=0.97)++watched;
    const size_t seasons=season_count(c);
    std::string kind=movie?"PELÍCULA":"SERIE  ·  "+(seasons>1?std::to_string(seasons)+" TEMPORADAS  ·  ":std::string())+std::to_string(c.entries.size())+(c.entries.size()==1?" EPISODIO":" EPISODIOS");
    text(lx,y,kind,accent,lw,tiny);y+=24;
    const std::string name=c.title.empty()?episode_parts(c.entries[0].title).second:c.title;
    const int name_h=std::min(2*TTF_FontHeight(display)+4,text_height(name,display,lw));
    text(lx,y,name,white,lw,display,2*TTF_FontHeight(display)+4);y+=name_h+10;
    {int cx=lx;auto chip=[&](const std::string& label){if(label.empty())return;const int w=text_width(label,small)+20;
            round({cx,y,w,28},6,{255,255,255,26});text(cx+10,y+(28-TTF_FontHeight(small))/2,label,white,w,small);cx+=w+8;};
        chip(c.year);chip(c.rating.empty()?"":"TMDB "+c.rating);if(seasons>1)chip(std::to_string(seasons)+" temporadas");else if(!movie)chip(std::to_string(c.entries.size())+" episodios");chip(wish_state==1?"En Mi lista":"");
        if(cx>lx)y+=44;}
    if(!c.description.empty()){const int most=4*TTF_FontLineSkip(small)+2;text(lx,y,c.description,mix(white,muted,0.25f),lw,small,most);y+=std::min(most,text_height(c.description,small,lw))+30;}
    else y+=8;
    // Buttons: play the selected episode (A) and Mi lista (R3).
    const Entry& cur=c.entries[sel];const auto parts=episode_parts(cur.title);
    const bool started=cur.progress>0&&cur.progress<0.97;
    const std::string play=movie?(started?"Continuar":"Ver ahora"):std::string(started?"Continuar":"Ver")+(seasons>1?" T"+std::to_string(cur.season)+(parts.first.empty()?"":" · E"+parts.first):parts.first.empty()?"":" episodio "+parts.first);
    const SDL_Rect b1{lx,y,text_width(play,font)+72,52};
    if(content&&movie)glow(b1,12);
    round(b1,12,strong);{const int px=b1.x+22,cy=b1.y+26;SDL_SetRenderDrawColor(renderer,on_accent.r,on_accent.g,on_accent.b,255);
        for(int col=0;col<15;++col){const int half=(15-col)*9/15;SDL_RenderDrawLine(renderer,px+col,cy-half,px+col,cy+half);}}
    text(b1.x+48,b1.y+(52-TTF_FontHeight(font))/2,play,on_accent,b1.w,font);hits.push_back({b1,static_cast<int>(sel)});
    if(wish_state>=0){const std::string w=wish_state==1?"En Mi lista":"+ Mi lista";const SDL_Rect b2{b1.x+b1.w+12,y,text_width(w,font)+48,52};
        round(b2,12,wish_state==1?mix(card_alt,accent,0.18f):card_alt);text(b2.x+24,b2.y+(52-TTF_FontHeight(font))/2,w,wish_state==1?accent:white,b2.w,font);hits.push_back({b2,-20});}
    y+=52+18;
    if(!movie&&c.entries.size()>24){ // long series: shortcuts to the newest episode and to a number
        const auto newest=episode_parts(c.entries.back().title).first;
        const std::string a="Más reciente"+(newest.empty()?std::string():" (E"+newest+")"),b="Ir al episodio";
        int x=lx;const int gy=y;x+=glyph(x,gy,"Y")+8;text(x,gy+(22-TTF_FontHeight(small))/2,a,white,300,small);
        hits.push_back({{lx,gy-4,x-lx+text_width(a,small),30},-21});x+=text_width(a,small)+24;
        x+=glyph(x,gy,"X")+8;text(x,gy+(22-TTF_FontHeight(small))/2,b,white,300,small);
        y+=40;}
    else y+=10;
    if(movie){if(started){progress_bar({lx,y,240,5},cur.progress,strong);text(lx+256,y-9,cur.badge,muted,300,small);}}
    else if(y<600){
        const std::string label=ranges.size()>1?"Tu progreso  ·  "+range_label(c,ranges,season_at):"Tu progreso";
        text(lx,y,label,white,400,small);text(lx+text_width(label,small)+10,y,std::to_string(watched)+" de "+std::to_string(s1-s0)+" vistos",muted,300,small);y+=30;
        const size_t n=s1-s0;
        if(n<=40){const int gap=4,w=std::max(4,(lw-gap*static_cast<int>(n-1))/static_cast<int>(n));
            for(size_t i=0;i<n;++i){const double p=c.entries[s0+i].progress;round({lx+static_cast<int>(i)*(w+gap),y,w,6},3,p>=0.97?strong:p>0?mix(line,strong,0.5f):line);}}
        else progress_bar({lx,y,lw,6},n?static_cast<double>(watched)/static_cast<double>(n):0,strong);
    }
    // Right side: the poster for a movie, the episode list for a series.
    if(movie){const SDL_Rect pr{1224-300,110,300,450};
        if(!c.artwork_cache.empty()){round({pr.x+10,pr.y+14,pr.w,pr.h},14,{0,0,0,120});
            Entry pic;pic.artwork=c.artwork;pic.artwork_cache=c.artwork_cache; // the movie's other pictures, to find a vertical one
            for(const auto& x:c.entries){if(!x.artwork.empty()&&x.artwork!=c.artwork)pic.artwork_alts.push_back(x.artwork);pic.artwork_alts.insert(pic.artwork_alts.end(),x.artwork_alts.begin(),x.artwork_alts.end());break;}
            poster_image(pic,pr);}
        return;}
    const SDL_Rect panel{640,96,584,566};
    round(panel,16,line);round({panel.x+1,panel.y+1,panel.w-2,panel.h-2},15,{card.r,card.g,card.b,236});
    int list_top=panel.y+64;
    if(ranges.size()>1){ // season tabs, scrolled so the active one shows
        std::vector<std::string> labels;std::vector<int> widths;int total=0;
        for(size_t k=0;k<ranges.size();++k){labels.push_back(range_label(c,ranges,k));widths.push_back(text_width(labels.back(),small)+28);total+=widths.back()+8;}
        // Show as many tabs as fit, the active one included, filling from the left.
        const int room=panel.w-40;size_t first_tab=season_at,last_tab=season_at;int used=widths[season_at];
        while(first_tab>0&&used+8+widths[first_tab-1]<=room){--first_tab;used+=8+widths[first_tab];}
        while(last_tab+1<labels.size()&&used+8+widths[last_tab+1]<=room){++last_tab;used+=8+widths[last_tab];}
        const int right=panel.x+panel.w-20;const bool more_left=first_tab>0,more_right=last_tab+1<labels.size();int x0=panel.x+20;
        for(size_t k=first_tab;k<=last_tab;++k){const SDL_Rect pill{x0,panel.y+18,widths[k],36};const bool on=k==season_at;x0+=widths[k]+8;
            round(pill,18,on?white:mix(card,white,0.08f));text(pill.x+14,pill.y+(36-TTF_FontHeight(small))/2,labels[k],on?ink:mix(white,muted,0.2f),pill.w,small);}
        if(more_left)text(panel.x+6,panel.y+24,"‹",muted,14,small);if(more_right)text(right+4,panel.y+24,"›",muted,14,small);(void)total;
        const std::string count=std::to_string(s1-s0)+" episodios";text(panel.x+panel.w-24-text_width(count,tiny),panel.y+64,count,muted,200,tiny);
        list_top=panel.y+86;
    }else{
        text(panel.x+24,panel.y+20,"Episodios",white,300,title);
        const std::string count=std::to_string(sel+1)+" de "+std::to_string(c.entries.size());text(panel.x+panel.w-24-text_width(count,small),panel.y+22,count,muted,200,small);
    }
    const int row_h=78,rows=(panel.y+panel.h-12-list_top)/row_h;const size_t n=s1-s0,vis=static_cast<size_t>(std::max(1,rows));
    const size_t local=sel-s0,first=s0+(n<=vis?0:std::min(n-vis,local>2?local-2:0));
    for(size_t i=first;i<s1&&i<first+vis;++i){const Entry& e=c.entries[i];const auto ep=episode_parts(e.title);
        const SDL_Rect r{panel.x+12,list_top+static_cast<int>(i-first)*row_h,panel.w-24,row_h-8};const bool chosen=content&&i==sel;
        if(chosen){glow(r,12);round(r,12,picked);}
        const SDL_Rect box{r.x+12,r.y+11,72,48};round(box,8,chosen?mix(card_alt,accent,0.15f):card_alt);
        const std::string num=ep.first.empty()?std::to_string(i-s0+1):ep.first;
        TTF_Font* nf=num.size()>=4?title:heading; // 4-digit episodes (One Piece) in a smaller size
        text(box.x+(box.w-text_width(num,nf))/2,box.y+(box.h-TTF_FontHeight(nf))/2,num,chosen?accent:white,box.w,nf);
        if(e.progress>0){rect({box.x,box.y+box.h-4,box.w,4},{0,0,0,140});rect({box.x,box.y+box.h-4,static_cast<int>(box.w*std::min(1.0,e.progress)),4},strong);}
        const bool done=e.progress>=0.97;const int tw=r.w-120-(done?36:0);
        text(r.x+100,r.y+14,ep.second.empty()?e.title:ep.second,chosen?white:mix(white,muted,0.25f),tw,font,TTF_FontHeight(font)+2);
        text(r.x+100,r.y+42,e.badge.empty()?"Episodio "+num:e.badge,chosen?accent:muted,tw,small,TTF_FontHeight(small)+2);
        if(done){fill_circle(r.x+r.w-26,r.y+r.h/2,12,strong);SDL_SetRenderDrawColor(renderer,on_accent.r,on_accent.g,on_accent.b,255);
            const int cx=r.x+r.w-26,cy=r.y+r.h/2;for(int k=0;k<2;++k){SDL_RenderDrawLine(renderer,cx-6,cy+k,cx-2,cy+4+k);SDL_RenderDrawLine(renderer,cx-2,cy+4+k,cx+6,cy-4+k);}}
        hits.push_back({r,static_cast<int>(i)});}
    if(n>vis){const int track=panel.y+panel.h-14-list_top,bar=std::max(30,track*static_cast<int>(vis)/static_cast<int>(n));
        const int by=list_top+static_cast<int>((track-bar)*static_cast<long>(first-s0)/static_cast<long>(n-vis));
        round({panel.x+panel.w-8,list_top,3,track},1,{255,255,255,20});round({panel.x+panel.w-8,by,3,bar},1,accent);}
}
void View::draw_live(const Catalog& c,size_t selected){
    char num[16];
    text(hleft,86,c.title.empty()?"TV en vivo":c.title,white,700,large,48);
    const size_t pages=(c.entries.size()+live_rows-1)/live_rows,start=selected<live_rows?0:selected-live_rows+1;
    text(hleft,132,std::to_string(c.entries.size())+" canales"+(pages>1?"  ·  página "+std::to_string(selected/live_rows+1)+" de "+std::to_string(pages):""),muted,560,small,24);
    for(size_t i=start;i<c.entries.size()&&i<start+live_rows;++i){const auto& e=c.entries[i];const int y=172+static_cast<int>(i-start)*62;
        const SDL_Rect r{hleft,y,560,56};const bool chosen=i==selected&&nav_focus<0;
        if(chosen){glow(r,10);round(r,10,picked);}
        std::snprintf(num,sizeof num,"%03zu",i+1);text(r.x+14,y+(56-TTF_FontHeight(mono))/2,num,muted,50,mono);
        const SDL_Rect box{r.x+64,y+9,68,38};round(box,6,card_alt);
        if(!e.artwork_cache.empty())image(e.artwork,e.artwork_cache,{box.x+4,box.y+3,box.w-8,box.h-6},false);
        text(r.x+148,y+(56-TTF_FontHeight(font))/2,e.title,chosen?white:mix(white,muted,0.3f),390,font,TTF_FontHeight(font)+2);
        hits.push_back({r,static_cast<int>(i)});}
    if(c.entries.empty())return;
    const Entry& e=c.entries[std::min(selected,c.entries.size()-1)];
    const SDL_Rect p{660,172,564,490};
    round(p,16,line);round({p.x+1,p.y+1,p.w-2,p.h-2},15,card);
    SDL_RenderSetClipRect(renderer,&p);fill_circle(p.x+p.w-60,p.y+p.h-40,190,mix(card,accent,0.07f));SDL_RenderSetClipRect(renderer,nullptr);
    const SDL_Rect logo{p.x+32,p.y+32,232,130};round(logo,12,card_alt);
    if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,{logo.x+16,logo.y+14,logo.w-32,logo.h-28},false)){
        std::string initials;for(size_t i=0;i<e.title.size()&&initials.size()<3;++i)if((i==0||e.title[i-1]==' ')&&std::isalnum(static_cast<unsigned char>(e.title[i])))initials+=static_cast<char>(std::toupper(static_cast<unsigned char>(e.title[i])));
        text(logo.x+(logo.w-text_width(initials,large))/2,logo.y+(logo.h-TTF_FontHeight(large))/2,initials,mix(card_alt,white,0.5f),logo.w,large);}
    const int lw=text_width("EN VIVO",tiny);fill_circle(p.x+p.w-38-lw,p.y+44,5,{240,54,76,255});text(p.x+p.w-28-lw,p.y+44-TTF_FontHeight(tiny)/2,"EN VIVO",white,100,tiny);
    std::snprintf(num,sizeof num,"%03zu",std::min(selected,c.entries.size()-1)+1);
    text(p.x+32,p.y+190,std::string(num)+"  ·  "+(c.title.empty()?"TV en vivo":c.title),muted,500,mono);
    text(p.x+32,p.y+216,e.title,white,500,large,TTF_FontHeight(large)*2+4);
    text(p.x+32,p.y+330,"Señal en directo. Pulsa A para verla en pantalla completa.",mix(white,muted,0.35f),500,small,TTF_FontHeight(small)*2+4);
    const std::string watch="Ver en vivo",fav=favorite?"En favoritos":"+ Favoritos";
    const SDL_Rect b1{p.x+32,p.y+p.h-84,text_width(watch,font)+72,52},b2{b1.x+b1.w+12,b1.y,text_width(fav,font)+48,52};
    round(b1,12,strong);{const int px=b1.x+22,cy=b1.y+26;SDL_SetRenderDrawColor(renderer,on_accent.r,on_accent.g,on_accent.b,255);
        for(int col=0;col<15;++col){const int half=(15-col)*9/15;SDL_RenderDrawLine(renderer,px+col,cy-half,px+col,cy+half);}}
    text(b1.x+48,b1.y+(52-TTF_FontHeight(font))/2,watch,on_accent,b1.w,font);
    round(b2,12,favorite?mix(card_alt,accent,0.18f):card_alt);text(b2.x+24,b2.y+(52-TTF_FontHeight(font))/2,fav,favorite?accent:white,b2.w,font);
    hits.push_back({b1,static_cast<int>(std::min(selected,c.entries.size()-1))});hits.push_back({b2,-20});
}
void View::draw_grid(const Catalog& c,size_t selected,bool full_memory){
    if(detail_view(c)){draw_detail(c,selected);return;}
    if(live_list(c)){draw_live(c,selected);return;}
    text(34,86,c.title.empty()?"Explorar":c.title,white,900,large,48);
    if(!full_memory)text(36,124,"Modo Album: abre con R sobre un juego para reproducir.",gold,950,small,24);
    else if(!c.entries.empty())text(36,124,std::to_string(c.entries.size())+" opciones  |  "+label(c.entries[std::min(selected,c.entries.size()-1)].kind,c.entries[std::min(selected,c.entries.size()-1)].program_type),muted,900,small,24);
    if(!c.entries.empty()&&c.entries[selected].kind==EntryKind::Channel){const SDL_Rect fav{1086,92,160,34};
        round(fav,17,favorite?strong:card_alt);text(fav.x+16,fav.y+7,favorite?"Quitar favorito":"+ Favorito",favorite?on_accent:white,140,small,24);hits.push_back({fav,-20});}
    else if(wish_state>=0){const std::string caption=wish_state?"En Mi lista  (R3)":"+ Mi lista  (R3)";const SDL_Rect wish{1246-text_width(caption,small)-32,92,text_width(caption,small)+32,34};
        round(wish,17,wish_state?strong:card_alt);text(wish.x+16,wish.y+7,caption,wish_state?on_accent:white,wish.w,small,24);hits.push_back({wish,-20});}
    if(!c.entries.empty()&&c.entries[selected].kind!=EntryKind::Channel&&wish_state<0)text(1150,96,std::to_string(selected+1)+" / "+std::to_string(c.entries.size()),muted,120,small,24);
    int top=156;
    if(wide(c)){
        const int w=(1212-2*gap)/3,h=208;const size_t start=(selected/6)*6;
        for(size_t i=start;i<c.entries.size()&&i<start+6;++i){const int k=static_cast<int>(i-start);
            const SDL_Rect r{left+(k%3)*(w+gap),top+(k/3)*(h+gap),w,h};draw_wide_card(c.entries[i],r,i==selected&&nav_focus<0);hits.push_back({r,static_cast<int>(i)});}
        return;
    }
    if(detail(c)){
        round({34,154,1212,132},14,card);rect({34,170,5,100},strong);
        round({52,162,84,116},8,card_alt);image(c.artwork,c.artwork_cache,{54,164,80,112});
        text(156,166,"Listo para ver",accent,800,small);
        text(156,192,c.description.empty()?"Elige una pelicula o un episodio para comenzar.":c.description,muted,1070,small,88);top=306;
    }
    const int cols=columns(c),count=page_size(c);
    // Continuous scroll: the grid moves one row at a time, keeping the selected row in view.
    const size_t per_row=static_cast<size_t>(std::max(1,cols)),visible_rows=std::max<size_t>(1,static_cast<size_t>(count)/per_row),row=selected/per_row;
    const size_t start=(row<visible_rows?0:row-visible_rows+1)*per_row;
    if(poster_grid(c)){ // movies and series: 7 x 2 covers, the focused one drawn last so its ring stays on top
        const int pgap=(1212-cols*grid_poster_w)/(cols-1);long focused=-1;
        auto at=[&](size_t i){const int k=static_cast<int>(i-start);return SDL_Rect{left+(k%cols)*(grid_poster_w+pgap),top+(k/cols)*(grid_poster_h+52),grid_poster_w,grid_poster_h};};
        for(size_t i=start;i<c.entries.size()&&i<start+count;++i){const SDL_Rect r=at(i);hits.push_back({{r.x,r.y,r.w,r.h+40},static_cast<int>(i)});
            if(i==selected&&nav_focus<0){focused=static_cast<long>(i);continue;}
            draw_poster(c.entries[i],r,false,false);}
        if(focused>=0)draw_poster(c.entries[static_cast<size_t>(focused)],at(static_cast<size_t>(focused)),true,false);
    }else if(category_grid(c)){ // categories and sections: 4 x 4 compact cards
        const int w=(1212-gap*3)/4,h=(content_bottom-8-top-gap*3)/4;
        for(size_t i=start;i<c.entries.size()&&i<start+count;++i){const int k=static_cast<int>(i-start);
            const SDL_Rect cr{left+(k%4)*(w+gap),top+(k/4)*(h+gap),w,h};
            draw_category(c.entries[i],cr,i==selected&&nav_focus<0);hits.push_back({cr,static_cast<int>(i)});}
    }else{
    const int w=(1212-gap*(cols-1))/cols;
    const int h=detail(c)?148:cols==5?222:cols==4?138:216;
    for(size_t i=start;i<c.entries.size()&&i<start+count;++i){const auto& e=c.entries[i];const int k=static_cast<int>(i-start),x=left+(k%cols)*(w+gap),y=top+(k/cols)*(h+gap);
        const bool chosen=i==selected&&nav_focus<0;const SDL_Rect cr{x,y,w,h};
        if(chosen)glow(cr,12);
        round(cr,12,chosen?picked:card);
        const bool poster=e.kind==EntryKind::Asset,channel=e.kind==EntryKind::Channel;
        const int art_h=poster?h-62:channel?h-52:detail(c)?70:124;
        round({x+6,y+6,w-12,art_h},9,card_alt);
        const bool cover=!poster&&!channel&&e.kind==EntryKind::Episode;
        if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,cover?SDL_Rect{x+6,y+6,w-12,art_h}:SDL_Rect{x+10,y+9,w-20,art_h-6},cover)){
            const char* icon=poster?(e.program_type=="0"?"SERIES":"CINE"):channel?"TV":e.kind==EntryKind::Favorites?"*":e.kind==EntryKind::Resume?">":e.kind==EntryKind::SearchAction?"?":e.kind==EntryKind::Section?(e.program_type=="0"?"SERIES":"CINE"):e.kind==EntryKind::LiveSection?"EN VIVO":e.kind==EntryKind::Episode?">":"+";
            text(x+16,y+std::max(12,(art_h-36)/2),icon,chosen?accent:muted,w-30,heading,45);
        }
        if(poster||channel){const int tw=text_width(label(e.kind,e.program_type),small)+16;round({x+10,y+10,tw,24},12,poster?strong:accent);
            text(x+18,y+12,label(e.kind,e.program_type),on_accent,tw,small,22);}
        if(e.kind==EntryKind::Episode&&e.progress>=0)progress_bar({x+10,y+art_h+2,w-20,4},e.progress,strong);
        text(x+12,y+art_h+10,e.display_title.empty()?e.title:e.display_title,white,w-24,poster||channel||e.kind==EntryKind::Episode?small:font,poster?46:channel?42:std::max(20,h-art_h-40));
        if(!poster&&!channel)text(x+12,y+h-26,e.badge.empty()?label(e.kind,e.program_type):e.badge,e.badge.empty()?muted:accent,w-24,small,22);
        if(chosen&&favorite&&channel){round({x+w-40,y+10,28,24},12,strong);text(x+w-32,y+11,"*",on_accent,24,font);}
        hits.push_back({cr,static_cast<int>(i)});
    }
    }
    if(c.entries.empty())text(36,200,c.title=="Mi lista"?"Tu lista esta vacia.\nEn una pelicula o serie pulsa R3 (o toca + Mi lista) para guardarla aqui.":c.title=="Favoritos"?"Tus canales favoritos apareceran aqui.\nSelecciona un canal y pulsa el stick derecho para guardarlo.":c.title=="Recientes"?"Aqui aparecera lo que veas, con el capitulo y el minuto donde te quedaste.":"No hay contenido para mostrar.",muted,900,font,150);
}
void View::draw_wide_card(const Entry& e,SDL_Rect r,bool chosen){
    if(chosen)glow(r,14);
    round(r,14,chosen?picked:card);
    const SDL_Rect art{r.x+10,r.y+10,128,r.h-20};round(art,9,card_alt);
    if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,art))text(art.x+40,art.y+art.h/2-20,e.kind==EntryKind::Asset&&e.program_type=="0"?"SE":">",muted,60,heading);
    const int tx=r.x+154,tw=r.w-168;
    if(e.kind==EntryKind::Asset){
        text(tx,r.y+14,e.title,white,tw,font,84);
        const char* kind=e.program_type=="0"?"SERIE":"PELICULA";const int kw=text_width(kind,small)+16;
        round({tx,r.y+r.h-74,kw,24},12,e.program_type=="0"?accent:strong);text(tx+8,r.y+r.h-72,kind,e.program_type=="0"?on_accent:white,kw,small,22);
        text(tx,r.y+r.h-40,chosen?"A: abrir   R3: quitar":"",accent,tw,small,22);
        return;
    }
    const std::string episode=plain_title(e);
    text(tx,r.y+14,e.show.empty()?episode:e.show,white,tw,font,56);
    if(!e.show.empty())text(tx,r.y+74,episode,muted,tw,small,44);
    text(tx,r.y+r.h-50,e.badge,accent,tw,small,22);
    progress_bar({tx,r.y+r.h-22,tw,6},e.progress,strong);
}
void View::draw(const Catalog& c,size_t selected,const std::string& status,bool full_memory){
    poll_images();hits.clear();background();
    const bool home=is_home(c);
    if(home){draw_home(c,selected);
        if(selected==0&&hero_count>1)footer(status,{{"A","Ver"},{"Izq / Der","Destacado"},{"X","Buscar"},{"L / R","Sección"},{"ZL / ZR","Fila"},{"+","Salir"}});
        else footer(status,{{"A","Abrir"},{"B","Volver"},{"X","Buscar"},{"L / R","Sección"},{"ZL / ZR","Fila"},{"+","Salir"}});}
    else{draw_grid(c,selected,full_memory);
        if(detail_view(c)&&season_ranges(c).size()>1)footer(status,{{"A","Reproducir"},{"B","Volver"},{"Izq / Der",season_count(c)>1?"Temporada":"Bloque"},{"X","Ir al episodio"},{"Y","Más reciente"},{"R3","Mi lista"},{"L / R","Sección"},{"+","Salir"}});
        else if(detail_view(c))footer(status,{{"A","Reproducir"},{"B","Volver"},{"X","Ir al episodio"},{"R3","Mi lista"},{"ZL / ZR","Página"},{"L / R","Sección"},{"+","Salir"}});
        else if(live_list(c))footer(status,{{"A","Ver"},{"B","Volver"},{"R3","Favorito"},{"L / R","Sección"},{"ZL / ZR","Página"},{"+","Salir"}});
        else footer(status,{{"A","Abrir"},{"B","Volver"},{"X","Buscar"},{"R3","Favorito"},{"L / R","Sección"},{"ZL / ZR","Página"},{"+","Salir"}});}
    top_bar(home);
    if(donation_popup>=0)draw_donation_popup();
    SDL_RenderPresent(renderer);
}
// The donation invite: the app dimmed underneath, a panel with the text, the QR and a
// "En otra ocasion" button that only works when the countdown ends.
void View::draw_donation_popup(){
    rect({0,0,1280,720},{0,0,0,190});
    const SDL_Rect p{170,130,940,460};round({p.x-1,p.y-1,p.w+2,p.h+2},22,line);round(p,21,card);
    const int lx=p.x+48,lw=520;
    text(lx,p.y+44,support_title,white,lw,large);
    text(lx,p.y+112,support_popup_text,mix(white,muted,0.25f),lw,font,TTF_FontLineSkip(font)*8);
    const bool ready=donation_popup==0;const std::string label=ready?"En otra ocasión":"En otra ocasión ("+std::to_string(donation_popup)+")";
    const SDL_Rect b{lx,p.y+p.h-92,text_width(label,font)+(ready?84:48),52};
    round(b,12,ready?strong:card_alt);int x=b.x+24;
    if(ready)x+=glyph(x,b.y+15,"A")+12;
    text(x,b.y+(52-TTF_FontHeight(font))/2,label,ready?on_accent:muted,b.w,font);
    if(support_qr_size>0){
        const int cell=std::max(1,300/(support_qr_size+8)),box=cell*(support_qr_size+8);const SDL_Rect q{p.x+p.w-48-box,p.y+(p.h-box)/2-14,box,box};
        round({q.x-6,q.y-6,q.w+12,q.h+12},18,{255,255,255,255});
        for(int y=0;y<support_qr_size;++y)for(int x2=0;x2<support_qr_size;++x2)
            if(support_qr[y][x2]=='1')rect({q.x+(x2+4)*cell,q.y+(y+4)*cell,cell,cell},{0,0,0,255});
        text(q.x+(box-text_width(support_method,small))/2,q.y+box+18,support_method,accent,box,small);
    }
}
// Apoyar: voluntary donation page with the maintainers' public link and its QR.
void View::donation(){
    hits.clear();background();brand(hleft,19);
    text(76,112,"Donación",accent,400,title);
    text(76,148,support_title,white,720,large);
    text(76,212,support_team,accent,720,font);
    text(76,262,support_message,muted,640,font,90);
    const int pw=text_width(support_method,small)+24;
    round({76,372,pw,30},15,card_alt);text(88,372+(30-TTF_FontHeight(small))/2,support_method,white,400,small);
    text(76+pw+12,372+(30-TTF_FontHeight(mono))/2,support_url_label,muted,640-pw,mono,24);
    text(76,430,"Escanealo con la camara de tu telefono y revisa el destinatario y el importe antes de pagar.",white,620,small,50);
    if(support_qr_size>0){
        const int cell=std::max(1,340/(support_qr_size+8)),box=cell*(support_qr_size+8);const SDL_Rect q{1204-box,150,box,box};
        round({q.x-6,q.y-6,q.w+12,q.h+12},18,{255,255,255,255});
        for(int y=0;y<support_qr_size;++y)for(int x=0;x<support_qr_size;++x)
            if(support_qr[y][x]=='1')rect({q.x+(x+4)*cell,q.y+(y+4)*cell,cell,cell},{0,0,0,255});
        text(q.x+(box-text_width(support_method,small))/2,q.y+box+20,support_method,accent,box,small);
    }
    footer("Aportacion voluntaria: puedes usar la app sin donar.",{{"B","Volver"}});
    SDL_RenderPresent(renderer);
}
// Temas: 4-column grid of 248x138 cards, each a tiny app painted with its own palette.
void View::themes(int selected,int current){
    hits.clear();background();brand(hleft,19);
    text(76,92,"Temas",white,600,large);
    text(76,146,"Los colores de la familia OQB. Se aplican al momento; A los guarda.",muted,900,small);
    constexpr int cw=248,ch=138,g=14,x0=(1280-(4*cw+3*g))/2,y0=192;
    for(int i=0;i<theme_count;++i){const Palette p=palette(i,oled_on);const int x=x0+(i%4)*(cw+g),y=y0+(i/4)*(ch+g);
        if(i==selected)round({x-3,y-3,cw+6,ch+6},15,accent);
        round({x,y,cw,ch},12,p.line);round({x+1,y+1,cw-2,ch-2},11,p.bg);
        round({x+8,y+8,52,ch-16},6,p.panel);                       // sidebar
        for(int k=0;k<4;++k)rect({x+18,y+20+k*16,30,4},k==0?p.accent:mix(p.panel,white,0.18f));
        rect({x+12,y+18,3,8},p.accent);                            // chosen tab mark
        round({x+70,y+12,cw-82,26},6,p.accent);round({x+72,y+14,cw-86,22},5,p.panel); // row with accent border
        round({x+70,y+44,cw-82,26},6,p.panel);
        round({x+70,y+78,70,20},6,p.strong);
        text(x+70,y+ch-30,xs::themes[i].name,white,cw-130,small,24);
        if(i==current)text(x+cw-12-text_width("Actual",tiny),y+ch-26,"Actual",p.accent,80,tiny,20);
    }
    footer("",{{"A","Usar este tema"},{"B","Cancelar"},{"X",oled_on?"Negro puro: quitar":"Negro puro: activar"}});
    SDL_RenderPresent(renderer);
}
// Acerca de: the only place that names the original project and its author.
void View::about(){
    hits.clear();background();brand(hleft,19);
    text(76,120,"Acerca de",white,720,large);
    text(76,204,std::string("XuperTV NX ")+app_version+"  |  Nintendo Switch homebrew",white,1100,font);
    text(76,240,std::string("Mantenido por ")+support_team+".",muted,1100,font);
    text(76,300,"Créditos",accent,600,title);
    text(76,350,"Basado en Xuper TV, el proyecto original de Jona Ruacho, publicado con licencia MIT.\n"
        "Mejoras de reproducción y diseño de la 0.14.2 y 0.15.0: colaboradores de la comunidad.",white,1100,font,80);
    text(76,446,"Usa SDL2, SDL2_ttf, libmpv, FFmpeg, cURL, mbedTLS, libpng, libjpeg, libwebp y nlohmann/json. "
        "Sus licencias se incluyen en la carpeta licenses del paquete.",muted,1100,small,50);
    text(76,486,"Tipografías: Instrument Sans y JetBrains Mono (licencia OFL).",muted,1100,small,26);
    text(76,512,"Logos de canales: iptv-org (dominio público). Imágenes y datos de películas y series: TMDB.",muted,1100,small,26);
    text(76,538,"Este producto usa la API de TMDB, pero TMDB no lo respalda ni lo certifica.",muted,1100,small,26);
    text(76,580,"No es una aplicación oficial de Nintendo ni del proveedor del servicio.",muted,1100,small,26);
    footer("",{{"B","Volver"}});
    SDL_RenderPresent(renderer);
}
int View::hit(const Catalog&,size_t,int x,int y)const{
    // Tabs are recorded last, so search from the end to give them priority.
    for(auto it=hits.rbegin();it!=hits.rend();++it){const SDL_Rect& r=it->first;if(x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h)return it->second;}
    return -1;
}
void View::close(){
    images.reset();for(auto** f:{&font,&small,&large,&heading,&display,&tiny,&title,&mono})if(*f){TTF_CloseFont(*f);*f=nullptr;}
    if(renderer){SDL_DestroyRenderer(renderer);renderer=nullptr;}if(window){SDL_DestroyWindow(window);window=nullptr;}if(TTF_WasInit())TTF_Quit();if(SDL_WasInit(SDL_INIT_VIDEO))SDL_Quit();
}
}
