#include "view.hpp"
#include "trace.hpp"
#include "support_info.hpp"
#include "support_qr.hpp"
#include <algorithm>
#include <cctype>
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
    if(live_list(c))return 1;
    if(category_grid(c))return 4;
    return 3;
}
int View::page_size(const Catalog& c)const{const int col=columns(c);return live_list(c)?live_rows:category_grid(c)?16:col*(col==4?3:2);}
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
    if(featured){glyph(bx+8,below+46,"R3");text(bx+40,below+45,"Mi lista",muted,200,small);
        if(hero_count>1)for(int i=0;i<hero_count;++i){const bool on=i==hero_index%hero_count;round({hleft+i*16+(on?0:0)+(i>hero_index%hero_count?14:0),below+100,on?22:8,8},4,on?accent:mix(ink,white,0.3f));}}
}
void View::fill_circle(int cx,int cy,int r,SDL_Color color){round({cx-r,cy-r,2*r,2*r},r,color);}
// Poster card: 2:3 cover, progress on its bottom edge, title (and badge) underneath.
// The focused poster grows 6 % around its centre and gets the thin ring.
void View::draw_poster(const Entry& e,SDL_Rect r,bool chosen,bool badge){
    const std::string name=e.display_title.empty()?plain_title(e):e.display_title;
    const int caption_y=r.y+r.h+(chosen?14:9);
    if(chosen){const int dx=r.w*3/100,dy=r.h*3/100;r={r.x-dx,r.y-dy,r.w+2*dx,r.h+2*dy};glow(r,10);}
    round(r,10,card_alt);
    if(e.artwork_cache.empty()||!image(e.artwork,e.artwork_cache,r,true)){ // still loading: a quiet placeholder with the name
        round({r.x+12,r.y+r.h-26,r.w-24,6},3,mix(card_alt,white,0.10f));round({r.x+12,r.y+r.h-40,(r.w-24)*3/5,6},3,mix(card_alt,white,0.16f));
        text(r.x+12,r.y+14,e.show.empty()?name:e.show,mix(card_alt,white,0.55f),r.w-24,small,TTF_FontHeight(small)*4);}
    if(e.progress>=0){rect({r.x,r.y+r.h-4,r.w,4},{0,0,0,150});rect({r.x,r.y+r.h-4,static_cast<int>(r.w*std::min(1.0,e.progress)),4},strong);}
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
void View::draw_live(const Catalog& c,size_t selected){
    char num[16];
    text(hleft,86,c.title.empty()?"TV en vivo":c.title,white,700,large,48);
    const size_t pages=(c.entries.size()+live_rows-1)/live_rows,start=(selected/live_rows)*live_rows;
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
    const size_t start=(selected/count)*count;
    if(poster_grid(c)){ // movies and series: 7 x 2 covers, the focused one drawn last so its ring stays on top
        const int pgap=(1212-cols*grid_poster_w)/(cols-1);long focused=-1;
        auto at=[&](size_t i){const int k=static_cast<int>(i-start);return SDL_Rect{left+(k%cols)*(grid_poster_w+pgap),top+(k/cols)*(grid_poster_h+52),grid_poster_w,grid_poster_h};};
        for(size_t i=start;i<c.entries.size()&&i<start+count;++i){const SDL_Rect r=at(i);hits.push_back({{r.x,r.y,r.w,r.h+40},static_cast<int>(i)});
            if(i==selected&&nav_focus<0){focused=static_cast<long>(i);continue;}
            draw_poster(c.entries[i],r,false,false);}
        if(focused>=0)draw_poster(c.entries[static_cast<size_t>(focused)],at(static_cast<size_t>(focused)),true,false);
    }else if(category_grid(c)){ // categories and sections: 4 x 4 compact cards
        const int w=(1212-gap*3)/4,h=(content_bottom-8-top-gap*3)/4;
        for(size_t i=start;i<c.entries.size()&&i<start+count;++i){const auto& e=c.entries[i];const int k=static_cast<int>(i-start);
            const SDL_Rect cr{left+(k%4)*(w+gap),top+(k/4)*(h+gap),w,h};const bool chosen=i==selected&&nav_focus<0;
            if(chosen)glow(cr,12);
            round(cr,12,chosen?picked:card);rect({cr.x,cr.y+18,3,h-36},chosen?accent:line);
            text(cr.x+20,cr.y+16,e.display_title.empty()?e.title:e.display_title,white,w-36,font,TTF_FontHeight(font)*2+2);
            if(!e.badge.empty())text(cr.x+20,cr.y+h-30,e.badge,chosen?accent:muted,w-36,tiny,TTF_FontHeight(tiny)+2);
            hits.push_back({cr,static_cast<int>(i)});}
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
        footer(status,{{"A","Abrir"},{"B","Volver"},{"X","Buscar"},{"L / R","Sección"},{"ZL / ZR","Fila"},{"+","Salir"}});}
    else{draw_grid(c,selected,full_memory);
        if(live_list(c))footer(status,{{"A","Ver"},{"B","Volver"},{"R3","Favorito"},{"L / R","Sección"},{"ZL / ZR","Página"},{"+","Salir"}});
        else footer(status,{{"A","Abrir"},{"B","Volver"},{"X","Buscar"},{"R3","Favorito"},{"L / R","Sección"},{"ZL / ZR","Página"},{"+","Salir"}});}
    top_bar(home);
    SDL_RenderPresent(renderer);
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
