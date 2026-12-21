#include "catalog.hpp"
#include "player.hpp"
#include "service.hpp"
#include "view.hpp"
#include "trace.hpp"
#include "temporary_proxy.hpp"
#define JSON_NOEXCEPTION 1
#include "json.hpp"
#include <fstream>
#include <cstdio>
#include <algorithm>
#include <utility>
#include <vector>
#include <cstring>
#include <cmath>
#include "playback_state.hpp"
#include "saved_catalog.hpp"
#include "support_info.hpp"
#include "theme.hpp"
#include "logos.hpp"
#include "tmdb.hpp"
#include <thread>
#include <map>
#include <set>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <ctime>
#include <sys/stat.h>
#include <regex>
#include <atomic>
#ifdef __SWITCH__
#include <switch.h>

#endif
static bool search_keyboard(xs::View& view,const xs::Catalog& catalog,size_t selected,bool full_memory,std::string& value,
    const char* header="Buscar canales, peliculas y series",const char* guide="Escribe parte del titulo",bool numeric=false) {
#ifdef __SWITCH__
    (void)view;(void)catalog;(void)selected;(void)full_memory;
    SwkbdConfig keyboard;char buffer[241]{};
    if(R_FAILED(swkbdCreate(&keyboard,0)))return false;
    swkbdConfigMakePresetDefault(&keyboard);
    if(numeric)swkbdConfigSetType(&keyboard,SwkbdType_NumPad);
    swkbdConfigSetHeaderText(&keyboard,header);
    swkbdConfigSetGuideText(&keyboard,guide);
    swkbdConfigSetStringLenMax(&keyboard,numeric?5:80);
    const Result result=swkbdShow(&keyboard,buffer,sizeof(buffer));swkbdClose(&keyboard);
    if(R_FAILED(result))return false;
    value=buffer;return !value.empty();
#else
    (void)guide;(void)numeric;value.clear();SDL_StartTextInput();bool accepted=false,running=true;
    while(running){view.draw(catalog,selected,std::string(header)+": "+value+" | Enter: aceptar; Esc: cancelar",full_memory);
        SDL_Event event;while(SDL_PollEvent(&event)){
            if(event.type==SDL_QUIT)running=false;
            if(event.type==SDL_TEXTINPUT&&value.size()+std::strlen(event.text.text)<=240)value+=event.text.text;
            if(event.type==SDL_KEYDOWN){if(event.key.keysym.sym==SDLK_ESCAPE)running=false;
                if(event.key.keysym.sym==SDLK_RETURN){accepted=!value.empty();running=false;}
                if(event.key.keysym.sym==SDLK_BACKSPACE&&!value.empty()){
                    size_t cut=value.size()-1;while(cut>0&&(static_cast<unsigned char>(value[cut])&0xc0)==0x80)--cut;value.resize(cut);
                }
            }
        }SDL_Delay(10);
    }SDL_StopTextInput();return accepted;
#endif
}
int main(int argc,char** argv){
    xs::trace_reset();xs::trace("main:begin");
    const char* path=argc>1?argv[1]:
#ifdef __SWITCH__
        "sdmc:/switch/xuperswitch/catalog.m3u";
    Result rc=socketInitializeDefault();const bool network=R_SUCCEEDED(rc);
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    const auto type=appletGetAppletType();
    const bool full_memory=type==AppletType_Application||type==AppletType_SystemApplication;
#else
        "catalog.m3u";
    const bool full_memory=true;
#endif
    std::ifstream input(path);xs::Catalog catalog=xs::read_m3u(input);
    std::string status="Conectando...";
    {
#ifdef __SWITCH__
        std::ifstream proxy_file("sdmc:/switch/xuperswitch/proxy.json");
#else
        std::ifstream proxy_file("proxy.json");
#endif
        if(proxy_file){
            auto proxy_config=nlohmann::json::parse(proxy_file,nullptr,false);
            if(proxy_config.is_object()&&proxy_config.contains("proxy")&&proxy_config["proxy"].is_string()&&
               proxy_config.contains("segundos")&&proxy_config["segundos"].is_number_integer()){
                const auto duration=proxy_config["segundos"].get<long long>();
                if(duration>=1&&duration<=600&&xs::temporary_proxy.configure(proxy_config["proxy"].get<std::string>(),static_cast<int>(duration)))
                    xs::temporary_proxy.start();
            }
        }
    }
    if(!input.is_open())status="No se pudo abrir catalog.m3u.";
#ifdef __SWITCH__
    const bool romfs=R_SUCCEEDED(romfsInit()); // OQB fonts live in the .nro
#endif
    xs::View view;std::string error;view.theme_index=xs::load_theme();view.oled_on=xs::load_oled();
    if(!view.open(error)){xs::trace("main:view_failed");std::fprintf(stderr,"Pantalla: %s\n",error.c_str());
#ifdef __SWITCH__
        if(network)socketExit();
#endif
        return 1;
    }
    xs::PlaybackHistory playback_history;
    xs::SavedCatalog saved(
#ifdef __SWITCH__
        "sdmc:/switch/xuperswitch/library_state.json"
#else
        "library_state.json"
#endif
    );
    size_t selected=0;bool running=true,redraw=true,autoload=true;
    int info_page=0; // 1 Apoyar, 2 Acerca de, 3 Temas: full screen pages closed with B/A/Y or a touch
    int theme_sel=view.theme_index,theme_saved=view.theme_index;bool oled_saved=view.oled_on;
    Uint32 last_input=0,last_rotate=0; // Inicio banner turns to the next featured title after 6 s without input
    xs::Catalog root_catalog;
    std::atomic<bool> cancel_task{false};std::atomic<size_t> task_done{0},task_total{0};
    std::shared_ptr<xs::ServiceSession> session;
    std::vector<std::pair<xs::Catalog,size_t>> history;
    // Recientes: last thing watched per series/movie, with the episode and the minute reached.
    auto clock=[](double value){const int n=static_cast<int>(value);char b[24];
        if(n>=3600)std::snprintf(b,sizeof(b),"%d:%02d:%02d",n/3600,n/60%60,n%60);else std::snprintf(b,sizeof(b),"%d:%02d",n/60,n%60);return std::string(b);};
    // Marks every episode of a list with how far it was watched.
    auto mark_progress=[&](xs::Catalog& c){for(auto& e:c.entries){if(e.kind!=xs::EntryKind::Episode)continue;
        const double pos=playback_history.position(e.content_id);
        e.badge=pos>0?"Te quedaste en "+clock(pos):playback_history.finished(e.content_id)?"Visto":"";e.progress=playback_history.progress(e.content_id);}};
    auto recents=[&]{xs::Catalog c;c.title="Recientes";std::vector<std::string> seen;
        c.description="Lo ultimo que viste. Series: A abre sus episodios en el capitulo donde ibas. Peliculas: A continua.";
        for(auto e:saved.recent){if(e.kind!=xs::EntryKind::Episode)continue;
            const std::string key=e.series_id.empty()?"m"+e.content_id:"s"+e.series_id;
            if(std::find(seen.begin(),seen.end(),key)!=seen.end()){continue;}
            seen.push_back(key);
            if(e.show=="Inicio"||e.show=="Mi lista")e.show.clear(); // older builds saved the list name as the show
            std::string episode=e.title;if(episode.rfind("Reproducir: ",0)==0)episode.erase(0,12);
            e.display_title=e.show.empty()||e.show==episode?episode:e.show+" | "+episode;
            const double pos=playback_history.position(e.content_id);
            e.badge=pos>0?"Te quedaste en "+clock(pos):playback_history.finished(e.content_id)?"Terminado":"Empezar";
            e.progress=playback_history.progress(e.content_id);
            c.entries.push_back(std::move(e));}
        return c;};
    // Channel logos from iptv-org for channels the service sends without one.
    auto add_logos=[](std::vector<xs::Entry>& list){for(auto& e:list)if(e.kind==xs::EntryKind::Channel&&e.artwork.empty()){
        e.artwork=xs::channel_logo(e.title);if(!e.artwork.empty())e.artwork_cache=xs::artwork_key(e.artwork);}};
    // Inicio data, loaded once after the catalog: featured titles for the banner, the newest movies
    // and series (a "2026" / "Estrenos" / "Popular" category when the service has one) and popular channels.
    std::vector<xs::Entry> featured,new_movies,new_series,live_popular,prefetch;bool featured_loaded=false;
    auto pick=[](const std::vector<xs::Entry>& list,std::initializer_list<const char*> prefer)->const xs::Entry*{
        for(const char* want:prefer)for(const auto& e:list)if((e.kind==xs::EntryKind::VodCategory||e.kind==xs::EntryKind::Category)&&xs::logo_key(e.title).find(want)!=std::string::npos)return &e;
        for(const auto& e:list)if(e.kind==xs::EntryKind::VodCategory||e.kind==xs::EntryKind::Category)return &e;
        return nullptr;};
    auto load_featured=[&]{
        featured_loaded=true;featured.clear();new_movies.clear();new_series.clear();live_popular.clear();
        for(const char* type:{"1","0"}){
            auto section=std::find_if(root_catalog.entries.begin(),root_catalog.entries.end(),[&](const xs::Entry& e){return e.kind==xs::EntryKind::Section&&e.program_type==type;});
            if(section==root_catalog.entries.end())continue;
            const auto cats=xs::service_browse(session,*section);if(!cats.ok)continue;
            for(const auto& e:cats.catalog.entries)if(e.kind==xs::EntryKind::VodCategory)prefetch.push_back(e); // covers fetched in the background
            const xs::Entry* cat=pick(cats.catalog.entries,{"estreno","2026","nuevo","novedad","reciente","2025","popular"});if(!cat)continue;
            const auto list=xs::service_browse(session,*cat);if(!list.ok)continue;
            auto& out=type[0]=='1'?new_movies:new_series;
            for(const auto& e:list.catalog.entries)if(e.kind==xs::EntryKind::Asset&&out.size()<14){auto copy=e;if(copy.program_type.empty())copy.program_type=type;out.push_back(std::move(copy));}
        }
        if(const xs::Entry* cat=pick(root_catalog.entries,{"masvisto","popular","nacional","deporte"})){
            const auto list=xs::service_channels(session,cat->column_id);
            if(list.ok)for(const auto& e:list.catalog.entries){if(live_popular.size()>=14)break;live_popular.push_back(e);}
            add_logos(live_popular);}
        // Banner: 4 movies and 2 series with a picture; TMDB adds a wide backdrop, the year and the rating.
        for(int pass=0;pass<2;++pass)for(const auto& e:pass==0?new_movies:new_series){
            if(featured.size()>=(pass==0?4u:6u))break;if(e.artwork.empty())continue;
            xs::Entry f=e;xs::TmdbInfo info;
            if(!e.wide.empty()){f.artwork=e.wide;f.artwork_cache=xs::artwork_key(f.artwork);} // the service's own landscape picture
            if(xs::tmdb_lookup(e.title,e.program_type=="0",info)){
                if(!info.backdrop.empty()&&e.wide.empty()){f.artwork=info.backdrop;f.artwork_cache=xs::artwork_key(f.artwork);}
                if(f.description.empty())f.description=info.overview;
                char rating[16];std::snprintf(rating,sizeof rating,"%.1f",info.rating);for(char& ch:rating)if(ch=='.')ch=',';
                f.badge=info.year+(info.rating>0?std::string(info.year.empty()?"":"  ·  ")+"TMDB "+rating:"");}
            featured.push_back(std::move(f));}
    };
    int hero_index=0;
    bool jump_newest=false; // series page: touch on "Mas reciente"
    bool donation_checked=false,donation_open=false;Uint32 donation_since=0;
#ifdef __SWITCH__
    const char* donation_path="sdmc:/config/xupertv-nx/apoyo.txt"; // when the invite was last shown
#else
    const char* donation_path="apoyo.txt";
#endif
    // Series that the service lists once per season ("The Office T8", "Temporada 2", "Season 3", "S04")
    // become one card; opening it loads every season and the page shows them as season tabs.
    auto season_of=[](const std::string& title,std::string& base)->int{
        static const std::regex pattern(R"(^(.*?)[\s\-:|(\[]+(?:t|temp\.?|temporada|season|s)\s*0*([0-9]{1,2})\s*[)\]]?\s*$)",std::regex::icase);
        std::smatch m;
        if(std::regex_match(title,m,pattern)&&m[1].length()>0){base=m[1].str();while(!base.empty()&&(base.back()==' '||base.back()=='-'||base.back()==':'))base.pop_back();
            if(!base.empty())return std::atoi(m[2].str().c_str());}
        base=title;return 0;};
    auto group_seasons=[&](xs::Catalog& c){
        bool any=false;for(const auto& e:c.entries)if(e.kind==xs::EntryKind::Asset&&e.program_type=="0"){any=true;break;}
        if(!any)return;
        std::map<std::string,size_t> at;std::vector<xs::Entry> out;out.reserve(c.entries.size());
        auto add=[](xs::Entry& g,const std::string& id){const auto bar=id.find('|'),bar2=id.find('|',bar+1);const std::string cid=id.substr(bar+1,bar2-bar-1);
            for(const auto& x:g.season_ids)if(x.find("|"+cid+"|")!=std::string::npos)return;g.season_ids.push_back(id);};
        for(auto& e:c.entries){
            if(e.kind!=xs::EntryKind::Asset||e.program_type!="0"){out.push_back(std::move(e));continue;}
            std::string base;std::vector<std::string> ids=e.season_ids;
            if(ids.empty()){const int n=season_of(e.title,base);ids.push_back(std::to_string(n>0?n:1)+"|"+e.content_id+"|"+e.title);}else base=e.title;
            const std::string key=xs::search_key(base);const auto found=at.find(key);
            if(found==at.end()){xs::Entry g=std::move(e);g.title=base;g.display_title.clear();g.season_ids.clear();for(const auto& id:ids)add(g,id);at[key]=out.size();out.push_back(std::move(g));}
            else{auto& g=out[found->second];for(const auto& id:ids)add(g,id);if(g.artwork.empty()){g.artwork=e.artwork;g.artwork_cache=e.artwork_cache;}}
        }
        for(auto& g:out)if(g.season_ids.size()>1){
            std::sort(g.season_ids.begin(),g.season_ids.end(),[](const std::string& a,const std::string& b){return std::atoi(a.c_str())<std::atoi(b.c_str());});
            g.badge=std::to_string(g.season_ids.size())+" temporadas";}
        c.entries=std::move(out);};
    // Every season of a grouped series in one page; episodes carry their season number.
    auto load_seasons=[&](const xs::Entry& group)->xs::BrowseResult{
        xs::BrowseResult all;all.catalog.title=group.title;std::string last_status;
        for(const auto& id:group.season_ids){
            const auto bar=id.find('|'),bar2=id.find('|',bar+1);const int number=std::atoi(id.c_str());
            xs::Entry season=group;season.season_ids.clear();season.content_id=id.substr(bar+1,bar2-bar-1);season.title=id.substr(bar2+1);
            const auto r=xs::service_browse(session,season);if(!r.ok){last_status=r.status;continue;}
            if(all.catalog.description.empty())all.catalog.description=r.catalog.description;
            if(all.catalog.artwork.empty()){all.catalog.artwork=r.catalog.artwork;all.catalog.artwork_cache=r.catalog.artwork_cache;}
            for(auto e:r.catalog.entries){e.season=number;all.catalog.entries.push_back(std::move(e));}}
        all.ok=!all.catalog.entries.empty();
        all.status=all.ok?std::to_string(group.season_ids.size())+" temporadas. A: reproducir; izq/der: temporada; B: volver.":(last_status.empty()?"No se pudieron abrir las temporadas.":last_status);
        return all;};
    // Series / movie page: TMDB backdrop, year and rating when the build has a key (runs in the loader thread).
    auto decorate=[&](xs::Catalog& c,bool series){xs::TmdbInfo info;
        std::string base;season_of(c.title,base);
        if(base.empty()||!xs::tmdb_lookup(base,series,info))return;
        if(!info.backdrop.empty()&&c.backdrop.empty()){c.backdrop=info.backdrop;c.backdrop_cache=xs::artwork_key(c.backdrop);}
        if(c.artwork.empty()&&!info.poster.empty()){c.artwork=info.poster;c.artwork_cache=xs::artwork_key(c.artwork);}
        c.year=info.year;if(c.description.empty())c.description=info.overview;
        if(info.rating>0){char r[16];std::snprintf(r,sizeof r,"%.1f",info.rating);for(char& ch:r)if(ch=='.')ch=',';c.rating=r;}};
    // Where a series page starts: the episode in progress, else the one after the last watched.
    auto resume_index=[](const xs::Catalog& c)->size_t{size_t after=0;
        for(size_t i=0;i<c.entries.size();++i){const double p=c.entries[i].progress;if(p>0&&p<0.97)return i;if(p>=0.97)after=std::min(i+1,c.entries.size()-1);}
        return after;};
    // Inicio: featured banner, then Continua viendo, En vivo ahora, new movies and series, Mi lista
    // and the Temas / Apoyar / Acerca de tiles. TV en vivo, Peliculas and Series are tabs above.
    auto home=[&]{xs::Catalog c;c.title="Inicio";auto recent=recents().entries;size_t from=0;
        view.hero_count=static_cast<int>(featured.size());view.hero_index=hero_index;
        if(!featured.empty()){xs::Entry hero=featured[static_cast<size_t>(hero_index)%featured.size()];hero.group="hero";c.entries.push_back(hero);}
        else if(!recent.empty()){xs::Entry hero=recent[0];hero.group="hero";c.entries.push_back(hero);from=1;
            if(!hero.series_id.empty()){xs::Entry episodes=hero;episodes.query="open_series";c.entries.push_back(episodes);}}
        for(size_t i=from;i<recent.size()&&i<from+12;++i){auto e=recent[i];e.group="Continúa viendo";c.entries.push_back(std::move(e));}
        {std::vector<xs::Entry> live;for(const auto& e:saved.favorites){if(live.size()>=8)break;live.push_back(e);}
            for(const auto& e:live_popular){if(live.size()>=14)break;if(std::none_of(live.begin(),live.end(),[&](const xs::Entry& x){return x.channel_code==e.channel_code;}))live.push_back(e);}
            add_logos(live);for(auto& e:live){e.group="En vivo ahora";c.entries.push_back(std::move(e));}}
        for(auto e:new_movies){e.group="Películas nuevas";c.entries.push_back(std::move(e));}
        for(auto e:new_series){e.group="Series nuevas";c.entries.push_back(std::move(e));}
        size_t wishes=0;for(auto e:saved.wishlist){if(wishes++>=12)break;e.group="Mi lista";c.entries.push_back(std::move(e));}
        xs::Entry themes;themes.title="Temas";themes.kind=xs::EntryKind::Themes;themes.group="Más";c.entries.push_back(themes);
        if(xs::support_enabled()){xs::Entry donate;donate.title="Apoyar";donate.kind=xs::EntryKind::Donation;donate.group="Más";c.entries.push_back(donate);}
        xs::Entry about;about.title="Acerca de";about.kind=xs::EntryKind::About;about.group="Más";c.entries.push_back(about);
        return c;};
    auto wishlist=[&]{xs::Catalog c;c.title="Mi lista";c.entries=saved.wishlist;return c;};
    // The movie or series a Mi lista action refers to: an Asset card, or the series/movie
    // whose episode list is open.
    auto wish_target=[&](xs::Entry& asset)->bool{
        if(catalog.entries.empty())return false;const auto& e=catalog.entries[std::min(selected,catalog.entries.size()-1)];
        if(e.kind==xs::EntryKind::Asset){asset=e;asset.group.clear();asset.query.clear();return true;}
        if(e.kind!=xs::EntryKind::Episode||catalog.title=="Recientes"||catalog.title=="Inicio")return false;
        if(!history.empty()){const auto& prev=history.back();
            if(prev.second<prev.first.entries.size()&&prev.first.entries[prev.second].kind==xs::EntryKind::Asset){asset=prev.first.entries[prev.second];asset.group.clear();return true;}}
        if(!e.series_id.empty()){asset={};asset.kind=xs::EntryKind::Asset;asset.content_id=e.series_id;asset.program_type="0";asset.column_id=e.column_id;
            asset.title=catalog.title;asset.artwork=catalog.artwork;asset.artwork_cache=catalog.artwork_cache;return true;}
        return false;};
    // Service calls never overlap: the loader and the category-cover worker take turns.
    std::mutex service_mutex;
    auto load=[&](auto task,const std::string& message,bool splash=false){
        cancel_task=false;task_done=0;task_total=0;std::atomic<bool> complete{false};
        const auto started=SDL_GetTicks();if(splash)view.splash(message);
        std::thread worker([&]{{std::lock_guard<std::mutex> hold(service_mutex);task();}complete.store(true);});
        while(!complete.load()||(splash&&SDL_GetTicks()-started<1100)){
            SDL_Event e;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT){running=false;cancel_task=true;}if(e.type==SDL_KEYDOWN&&(e.key.keysym.sym==SDLK_ESCAPE||e.key.keysym.sym==SDLK_b))cancel_task=true;}
#ifdef __SWITCH__
            if(!appletMainLoop()){running=false;cancel_task=true;}padUpdate(&pad);if(padGetButtonsDown(&pad)&HidNpadButton_B)cancel_task=true;
#endif
            const auto progress=task_total.load()?"  TV "+std::to_string(task_done.load())+"/"+std::to_string(task_total.load()):"";
            if(splash)view.splash(message);else view.draw(catalog,selected,message+progress+(cancel_task.load()?" - terminando consulta...":""),full_memory);
            SDL_Delay(16);
        }worker.join();
#ifdef __SWITCH__
        padUpdate(&pad);
#endif
    };
#ifdef __SWITCH__
    // Holding a direction repeats the move (after 380 ms, every 90 ms), like the HOME menu.
    constexpr u64 dir_mask=HidNpadButton_Up|HidNpadButton_StickLUp|HidNpadButton_Down|HidNpadButton_StickLDown|
        HidNpadButton_Left|HidNpadButton_StickLLeft|HidNpadButton_Right|HidNpadButton_StickLRight;
    u64 hold_dir=0;Uint32 hold_start=0,last_repeat=0;
#endif
    // Long lists: when the selection gets near the end of a movie / series / search list, the next
    // page from the service is loaded and appended (instead of a "Mas titulos" card that replaces the list).
    std::string extend_failed; // "<title>|<size>" of a list whose next page failed, so it is not retried in a loop
    auto extend=[&](bool forced)->bool{
        if(catalog.entries.empty()||!session)return false;
        const xs::Entry tail=catalog.entries.back();
        if(tail.kind!=xs::EntryKind::VodPage&&tail.kind!=xs::EntryKind::SearchPage)return false;
        const size_t near=static_cast<size_t>(std::max(1,view.page_size(catalog)));
        if(!forced&&selected+near<catalog.entries.size()-1)return false;
        const std::string mark=catalog.title+"|"+std::to_string(catalog.entries.size());
        if(!forced&&mark==extend_failed)return false;
        xs::BrowseResult more;load([&]{more=xs::service_browse(session,tail);},"Cargando más títulos...");
        if(!more.ok){extend_failed=mark;status=more.status;return false;}
        catalog.entries.pop_back();
        std::vector<std::string> seen;seen.reserve(catalog.entries.size());for(const auto& e:catalog.entries)seen.push_back(e.content_id);
        for(auto& e:more.catalog.entries){
            if(e.kind!=xs::EntryKind::VodPage&&e.kind!=xs::EntryKind::SearchPage&&!e.content_id.empty()&&std::find(seen.begin(),seen.end(),e.content_id)!=seen.end())continue;
            catalog.entries.push_back(std::move(e));}
        const std::string keep=catalog.entries[std::min(selected,catalog.entries.size()-1)].content_id;
        group_seasons(catalog);selected=std::min(selected,catalog.entries.size()-1);
        for(size_t i=0;i<catalog.entries.size();++i)if(catalog.entries[i].content_id==keep){selected=i;break;}
        mark_progress(catalog);
        status=std::to_string(catalog.entries.size()-(catalog.entries.back().kind==xs::EntryKind::VodPage||catalog.entries.back().kind==xs::EntryKind::SearchPage?1:0))+" títulos cargados.";
        return true;};

    // Movie and series category cards show three real covers from that category. A worker asks the
    // service for each category's first page in the background; covers are kept on the SD for 3 days.
#ifdef __SWITCH__
    const char* previews_path="sdmc:/config/xupertv-nx/portadas.tsv";
#else
    const char* previews_path="portadas.tsv";
#endif
    struct PreviewJob{std::shared_ptr<xs::ServiceSession> session;xs::Entry category;std::string key;};
    std::mutex preview_mutex;std::condition_variable preview_wake;std::deque<PreviewJob> preview_jobs;
    std::map<std::string,std::pair<long,std::vector<std::string>>> previews;std::set<std::string> preview_asked;bool preview_stop=false;
    {std::ifstream f(previews_path);std::string line;const long now=static_cast<long>(std::time(nullptr));
        while(std::getline(f,line)){std::vector<std::string> cols;size_t at=0;
            while(at<=line.size()){const size_t tab=line.find('\t',at);cols.push_back(line.substr(at,tab==std::string::npos?std::string::npos:tab-at));if(tab==std::string::npos)break;at=tab+1;}
            if(cols.size()<2)continue;const long when=std::atol(cols[1].c_str());if(now-when>3L*86400)continue;
            previews[cols[0]]={when,std::vector<std::string>(cols.begin()+2,cols.end())};}}
    auto save_previews=[&]{
#ifdef __SWITCH__
        mkdir("sdmc:/config",0777);mkdir("sdmc:/config/xupertv-nx",0777);
#endif
        std::ofstream f(previews_path,std::ios::trunc);for(const auto& [k,v]:previews){f<<k<<'\t'<<v.first;for(const auto& x:v.second)f<<'\t'<<x;f<<'\n';}};
    std::thread preview_worker([&]{
        for(;;){PreviewJob job;
            {std::unique_lock<std::mutex> lock(preview_mutex);preview_wake.wait(lock,[&]{return preview_stop||!preview_jobs.empty();});if(preview_stop)return;job=preview_jobs.front();preview_jobs.pop_front();}
            xs::BrowseResult r;{std::lock_guard<std::mutex> hold(service_mutex);r=xs::service_browse(job.session,job.category);}
            std::vector<std::string> found;
            if(r.ok)for(const auto& e:r.catalog.entries)if(e.kind==xs::EntryKind::Asset&&!e.artwork.empty()&&found.size()<6){
                found.push_back(e.artwork);found.push_back(e.artwork_cache.empty()?xs::artwork_key(e.artwork):e.artwork_cache);}
            std::lock_guard<std::mutex> lock(preview_mutex);
            if(r.ok){previews[job.key]={static_cast<long>(std::time(nullptr)),found};save_previews();}
        }});
    // After sign-in every movie and series category asks for its covers in the background, so the
    // Peliculas and Series tabs are ready (or nearly) when opened.
    auto queue_previews=[&](const std::vector<xs::Entry>& list){
        if(!session)return;std::lock_guard<std::mutex> lock(preview_mutex);
        for(const auto& e:list){if(e.column_id<0)continue;const std::string key=e.program_type+":"+std::to_string(e.column_id);
            if(previews.count(key)||!preview_asked.insert(key).second)continue;xs::Entry page=e;page.page=1;preview_jobs.push_back({session,page,key});}
        preview_wake.notify_one();};
    // Fills the covers of the category cards on screen, asking the worker for the missing ones.
    auto fill_previews=[&]()->bool{
        if(!session||catalog.entries.empty()||catalog.entries[0].kind!=xs::EntryKind::VodCategory)return false;
        bool changed=false;std::lock_guard<std::mutex> lock(preview_mutex);
        for(auto it=catalog.entries.rbegin();it!=catalog.entries.rend();++it){auto& e=*it; // backwards: the first cards end up first in line
            if(e.kind!=xs::EntryKind::VodCategory||!e.previews.empty()||e.column_id<0)continue;
            const std::string key=e.program_type+":"+std::to_string(e.column_id);
            const auto found=previews.find(key);
            if(found!=previews.end()){if(!found->second.second.empty()){e.previews=found->second.second;changed=true;}continue;}
            if(preview_asked.insert(key).second){xs::Entry page=e;page.page=1;preview_jobs.push_front({session,page,key});preview_wake.notify_one();}
            else{auto queued=std::find_if(preview_jobs.begin(),preview_jobs.end(),[&](const PreviewJob& j){return j.key==key;}); // on screen: move to the front
                if(queued!=preview_jobs.begin()&&queued!=preview_jobs.end()){PreviewJob job=*queued;preview_jobs.erase(queued);preview_jobs.push_front(std::move(job));}}}
        return changed;};
    while(running){
#ifdef __SWITCH__
        if(!appletMainLoop())break;
#endif
        if(view.poll_images())redraw=true;
        if(!info_page&&fill_previews())redraw=true;
        if(redraw){view.favorite=!catalog.entries.empty()&&saved.contains(catalog.entries[std::min(selected,catalog.entries.size()-1)]);
            {xs::Entry asset;view.wish_state=wish_target(asset)?(saved.wished(asset)?1:0):-1;}if(info_page==1)view.donation();else if(info_page==2)view.about();else if(info_page==3)view.themes(theme_sel,theme_saved);else view.draw(catalog,selected,status,full_memory);redraw=false;}
        bool up=false,down=false,left=false,right=false,play=false,reload=false,login=autoload,search=false,back=false,next=false,previous=false,toggle_favorite=false,section_next=false,section_prev=false,toggle_proxy=false;int nav_action=-1;autoload=false;SDL_Event event;
        while(SDL_PollEvent(&event)){
            if(event.type==SDL_QUIT)running=false;
            if(event.type==SDL_WINDOWEVENT)redraw=true;
            if(event.type==SDL_MOUSEWHEEL){previous|=event.wheel.y>0;next|=event.wheel.y<0;}
            if(event.type==SDL_MOUSEBUTTONDOWN||event.type==SDL_FINGERDOWN){
                const int x=event.type==SDL_FINGERDOWN?int(event.tfinger.x*1280):event.button.x,y=event.type==SDL_FINGERDOWN?int(event.tfinger.y*720):event.button.y;
                if(info_page||donation_open){back=true;continue;}
                const int hit=view.hit(catalog,selected,x,y);
                if(hit==-21)jump_newest=true;else if(hit==-20)toggle_favorite=true;else if(hit<=-2)nav_action=-hit-2;else if(hit>=0){selected=static_cast<size_t>(hit);view.nav_focus=-1;play=true;}
            }
            if(event.type==SDL_KEYDOWN){
                switch(event.key.keysym.sym){
                    case SDLK_ESCAPE:running=false;break;
                    case SDLK_UP:up=true;break;
                    case SDLK_DOWN:down=true;break;
                    case SDLK_LEFT:left=true;break;
                    case SDLK_RIGHT:right=true;break;
                    case SDLK_f:toggle_favorite=true;break;
                    case SDLK_d:nav_action=5;break;
                    case SDLK_RETURN:play=true;break;
                    case SDLK_x:search=true;break;
                    case SDLK_l:reload=true;break;
                    case SDLK_y:login=true;break;
                    case SDLK_v:toggle_proxy=true;break;
                    case SDLK_b:back=true;break;
                    case SDLK_PAGEDOWN:next=true;break;
                    case SDLK_PAGEUP:previous=true;break;
                    case SDLK_e:section_next=true;break;
                    case SDLK_q:section_prev=true;break;
                }
            }
        }
#ifdef __SWITCH__
        padUpdate(&pad);u64 buttons=padGetButtonsDown(&pad);
        if(buttons&HidNpadButton_Plus)running=false;
        up|=(buttons&(HidNpadButton_Up|HidNpadButton_StickLUp))!=0;down|=(buttons&(HidNpadButton_Down|HidNpadButton_StickLDown))!=0;
        left|=(buttons&(HidNpadButton_Left|HidNpadButton_StickLLeft))!=0;right|=(buttons&(HidNpadButton_Right|HidNpadButton_StickLRight))!=0;
        toggle_favorite|=(buttons&HidNpadButton_StickR)!=0;if(buttons&HidNpadButton_Minus)nav_action=5;
        play|=(buttons&HidNpadButton_A)!=0;search|=(buttons&HidNpadButton_X)!=0;
        login|=(buttons&HidNpadButton_Y)!=0;
        back|=(buttons&HidNpadButton_B)!=0;
        // L / R: previous / next section from any screen. ZL / ZR: previous / next page (rows on Inicio).
        section_next|=(buttons&HidNpadButton_R)!=0;section_prev|=(buttons&HidNpadButton_L)!=0;
        next|=(buttons&HidNpadButton_ZR)!=0;previous|=(buttons&HidNpadButton_ZL)!=0;
        toggle_proxy|=(buttons&HidNpadButton_StickL)!=0;
        {const u64 held=padGetButtons(&pad)&dir_mask;const Uint32 now=SDL_GetTicks();
            if(held!=hold_dir){hold_dir=held;hold_start=now;last_repeat=now;}
            else if(held&&now-hold_start>380&&now-last_repeat>=90){last_repeat=now;
                up|=(held&(HidNpadButton_Up|HidNpadButton_StickLUp))!=0;down|=(held&(HidNpadButton_Down|HidNpadButton_StickLDown))!=0;
                left|=(held&(HidNpadButton_Left|HidNpadButton_StickLLeft))!=0;right|=(held&(HidNpadButton_Right|HidNpadButton_StickLRight))!=0;}}
#endif
        // L3 (clic stick izquierdo) / tecla V: activa o desactiva el proxy temporal para nuevas solicitudes.
        if(toggle_proxy){
            if(!xs::temporary_proxy.active_address().empty()){xs::temporary_proxy.stop();status="Proxy desactivado para nuevas solicitudes.";}
            else if(xs::temporary_proxy.start())status="Proxy activado temporalmente. Pulsa Y para reintentar la conexion.";
            else status="Configura proxy.json antes de activar el proxy.";
            redraw=true;
        }
        // Donation invite: first time the app opens, then at most once every 3 days, once Inicio is up.
        if(!donation_checked&&catalog.title=="Inicio"&&(featured_loaded||!session)&&xs::support_enabled()){donation_checked=true;
            const long long now=static_cast<long long>(std::time(nullptr));long long last=0;
            if(FILE* f=std::fopen(donation_path,"r")){if(std::fscanf(f,"%lld",&last)!=1)last=0;std::fclose(f);}
            if(last<=0||now-last>=xs::support_popup_every||now<last){
#ifdef __SWITCH__
                mkdir("sdmc:/config",0777);mkdir("sdmc:/config/xupertv-nx",0777);
#endif
                if(FILE* f=std::fopen(donation_path,"w")){std::fprintf(f,"%lld\n",now);std::fclose(f);}
                donation_open=true;donation_since=SDL_GetTicks();}}
        if(donation_open){
            const int wait=std::max(0,xs::support_popup_wait-static_cast<int>((SDL_GetTicks()-donation_since)/1000));
            if(wait!=view.donation_popup){view.donation_popup=wait;redraw=true;}
            if(wait==0&&(play||back)){donation_open=false;view.donation_popup=-1;redraw=true;}
            up=down=left=right=play=back=search=login=next=previous=section_next=section_prev=toggle_favorite=reload=false;nav_action=-1;jump_newest=false;}
        // Sections in tab order (Inicio, TV en vivo, Peliculas, Series, Favoritos, Recientes, Mi lista), wrapping around.
        if(!info_page&&nav_action<0&&(section_next||section_prev)){const int n=xs::View::tab_count,base=view.nav_focus>=0?view.nav_focus:view.active_nav;
            nav_action=(base+(section_next?1:n-1))%n;view.nav_focus=-1;}
        {const Uint32 now=SDL_GetTicks();
            if(up||down||left||right||play||back||search||login||next||previous||section_next||section_prev||toggle_favorite||nav_action>=0)last_input=now;
            if(!info_page&&catalog.title=="Inicio"&&featured.size()>1&&now-last_input>6000&&now-last_rotate>6000){
                last_rotate=now;++hero_index;const size_t keep=selected;catalog=home();selected=std::min(keep,catalog.entries.size()-1);redraw=true;}}
        // Temas: the d-pad applies each theme live; A saves, B restores, X toggles pure black.
        if(info_page==3){
            int sel=theme_sel;bool oled=view.oled_on;
            if(left&&sel%4>0)--sel;if(right&&sel%4<3&&sel+1<xs::theme_count)++sel;
            if(up&&sel>=4)sel-=4;if(down&&sel+4<xs::theme_count)sel+=4;
            if(search)oled=!oled;
            if(sel!=theme_sel||oled!=view.oled_on){theme_sel=sel;view.set_theme(sel,oled);redraw=true;}
            if(play){status=xs::save_theme(theme_sel,view.oled_on)?std::string("Tema ")+xs::themes[theme_sel].name+" guardado.":"No se pudo guardar el tema en la SD.";
                theme_saved=theme_sel;oled_saved=view.oled_on;info_page=0;redraw=true;}
            else if(back){view.set_theme(theme_saved,oled_saved);theme_sel=theme_saved;info_page=0;redraw=true;}
            SDL_Delay(10);continue;
        }
        if(info_page){if(back||play||login){info_page=0;redraw=true;}SDL_Delay(10);continue;}
        if(view.nav_focus>=0){
            if(left){view.nav_focus=(view.nav_focus+xs::View::tab_count-1)%xs::View::tab_count;redraw=true;}if(right){view.nav_focus=(view.nav_focus+1)%xs::View::tab_count;redraw=true;}
            if(down||back){view.nav_focus=-1;redraw=true;back=false;}if(play){nav_action=view.nav_focus;play=false;}
            up=down=left=right=next=previous=false;
        }else if(up&&catalog.entries.empty()){view.nav_focus=view.active_nav;up=false;redraw=true;}
        // Series page: Y jumps to the newest episode, X asks for an episode number (long series like One Piece).
        if(!info_page&&view.nav_focus<0&&nav_action<0&&view.detail_page(catalog)&&catalog.entries.size()>1){
            if(login){login=false;jump_newest=true;}
            if(search){search=false;std::string number;
                if(search_keyboard(view,catalog,selected,full_memory,number,"Ir al episodio","Numero de episodio",true)){
                    const int wanted=std::atoi(number.c_str());const int season=catalog.entries[selected].season;long found=-1;
                    auto episode=[](const std::string& t){return t.rfind("Episodio ",0)==0?std::atoi(t.c_str()+9):0;};
                    for(int pass=0;pass<2&&found<0;++pass)for(size_t i=0;i<catalog.entries.size();++i) // this season first, then any
                        if(episode(catalog.entries[i].title)==wanted&&(pass==1||catalog.entries[i].season==season)){found=static_cast<long>(i);break;}
                    if(found<0&&wanted>0&&static_cast<size_t>(wanted)<=catalog.entries.size())found=wanted-1;
                    if(found>=0){selected=static_cast<size_t>(found);status="Episodio "+std::to_string(wanted)+". A: reproducir.";}
                    else status="No hay episodio "+number+" en esta serie.";}
                redraw=true;}
            if(jump_newest){jump_newest=false;selected=catalog.entries.size()-1;status="Episodio más reciente. A: reproducir.";redraw=true;}
        }
        jump_newest=false;
        if(nav_action==0)login=true;
        if(login){
            if(!session){
                xs::LoginAttempt attempt;xs::trace("bootstrap:begin");
                load([&]{attempt=xs::service_bootstrap(
#ifdef __SWITCH__
                    "sdmc:/switch/xuperswitch/service.json"
#else
                    "service.json"
#endif
                );},"Cargando tu catalogo...",true);
                xs::trace(attempt.authenticated?"bootstrap:accepted":"bootstrap:failed");
                session=attempt.session;status=attempt.status;root_catalog=std::move(attempt.catalog);
            }
            if(session&&root_catalog.entries.empty()){
                xs::BrowseResult result;load([&]{result=xs::service_root(session);},"Reintentando carga del catalogo...");status=result.status;if(result.ok)root_catalog=std::move(result.catalog);
            }
            if(session&&!featured_loaded&&!root_catalog.entries.empty()){load([&]{load_featured();},"Preparando tu inicio...",true);queue_previews(prefetch);}
            if(session){catalog=home();if(!root_catalog.entries.empty())status="Elige que quieres ver. X: buscar en todo el catalogo.";else status+=" Pulsa Y para reintentar el catalogo.";}else {catalog.title="Sin conexion";status+=" Pulsa Y para reintentar.";}
            selected=0;history.clear();view.active_nav=0;view.nav_focus=-1;redraw=true;
        }
        if(nav_action>0){
            if(nav_action==5){history.emplace_back(catalog,selected);catalog=recents();selected=0;view.active_nav=5;view.nav_focus=-1;redraw=true;continue;}
            if(nav_action==6){history.emplace_back(catalog,selected);catalog=wishlist();selected=0;view.active_nav=6;view.nav_focus=-1;
                status=catalog.entries.empty()?"Guarda peliculas y series con R3 para verlas despues.":"A: abrir   R3: quitar de Mi lista";redraw=true;continue;}
            if(nav_action==4){history.emplace_back(catalog,selected);catalog={};catalog.title="Favoritos";catalog.entries=saved.favorites;add_logos(catalog.entries);selected=0;view.active_nav=4;view.nav_focus=-1;redraw=true;}
            else if(session){
                if(nav_action==1){history.emplace_back(catalog,selected);catalog={};catalog.title="TV en vivo";for(const auto& e:root_catalog.entries)if(e.kind==xs::EntryKind::Category)catalog.entries.push_back(e);selected=0;}
                else{const std::string type=nav_action==2?"1":"0";const auto i=std::find_if(root_catalog.entries.begin(),root_catalog.entries.end(),[&](const xs::Entry& e){return e.kind==xs::EntryKind::Section&&e.program_type==type;});
                    if(i!=root_catalog.entries.end()){xs::BrowseResult result;load([&]{result=xs::service_browse(session,*i);},"Cargando categorias...");status=result.status;if(result.ok){history.emplace_back(catalog,selected);catalog=std::move(result.catalog);catalog.title=i->title;selected=0;}}
                    else status="Esta seccion no esta disponible en el servicio.";
                }view.active_nav=nav_action;view.nav_focus=-1;redraw=true;
            }else{status="Sin sesion. Pulsa Y para reintentar la conexion.";redraw=true;}
        }
        if(toggle_favorite&&!catalog.entries.empty()){
            const auto entry=catalog.entries[selected];xs::Entry asset;
            if(entry.kind!=xs::EntryKind::Channel&&wish_target(asset)){
                if(!saved.toggle_wish(asset))status="No se pudo guardar Mi lista en la SD.";
                else{status=saved.wished(asset)?"Agregado a Mi lista: "+asset.title:"Quitado de Mi lista: "+asset.title;
                    if(catalog.title=="Mi lista"){catalog=wishlist();selected=catalog.entries.empty()?0:std::min(selected,catalog.entries.size()-1);}}
            }
            else if(entry.kind!=xs::EntryKind::Channel)status="R3 guarda canales en Favoritos y peliculas o series en Mi lista.";
            else if(!saved.toggle(entry))status="No se pudo guardar Favoritos en la SD.";
            else{status=saved.contains(entry)?"Canal guardado en Favoritos.":"Canal quitado de Favoritos.";if(catalog.title=="Favoritos"){catalog.entries=saved.favorites;selected=catalog.entries.empty()?0:std::min(selected,catalog.entries.size()-1);}}
            redraw=true;
        }
        if(search){
            if(!session)status="Pulsa Y para activar antes de buscar.";
            else{
                std::string query;
                if(search_keyboard(view,catalog,selected,full_memory,query)){
                    xs::BrowseResult result;xs::trace("catalog:search_begin");
                    load([&]{result=xs::service_search_all(session,query,[&](size_t done,size_t total){task_done=done;task_total=total;return !cancel_task.load();});},"Buscando canales, peliculas y series... B: detener TV");status=result.status;
                    xs::trace(result.ok?"catalog:search_loaded":"catalog:search_failed");
                    if(result.ok){history.emplace_back(std::move(catalog),selected);catalog=std::move(result.catalog);selected=0;}
                }
            }
#ifdef __SWITCH__
            padUpdate(&pad); // Consume the keyboard's confirmation button state.
#endif
            redraw=true;
        }
        if(back&&!history.empty()) {
            catalog=std::move(history.back().first);selected=history.back().second;history.pop_back();
            status="Elige un titulo o canal.";if(history.empty())view.active_nav=0;
            if(catalog.title=="Inicio"&&session){catalog=home();selected=std::min(selected,catalog.entries.empty()?0:catalog.entries.size()-1);}
            redraw=true;
        }
        if(!catalog.entries.empty()){
            const size_t page=view.page_size(catalog);const bool rows=catalog.title=="Inicio";
            // Inicio banner: Izq / Der change the featured title.
            if((left||right)&&catalog.title=="Inicio"&&featured.size()>1&&selected==0&&!catalog.entries.empty()&&catalog.entries[0].group=="hero"){
                const int n=static_cast<int>(featured.size());hero_index=((hero_index+(right?1:-1))%n+n)%n;catalog=home();selected=0;
                last_rotate=SDL_GetTicks();left=right=false;redraw=true;}
            auto step=[&](int dx,int dy){const long to=view.move(catalog,selected,dx,dy);if(to<0)view.nav_focus=view.active_nav;else selected=static_cast<size_t>(to);redraw=true;};
            if(up)step(0,-1);if(down)step(0,1);if(left)step(-1,0);if(right)step(1,0);
            if(next){if(rows)step(0,1);else selected=std::min(selected+page,catalog.entries.size()-1);redraw=true;}
            if(previous){if(rows){if(view.move(catalog,selected,0,-1)>=0)step(0,-1);}else selected=selected>=page?selected-page:0;redraw=true;}
            if(!rows&&(up||down||left||right||next||previous)&&extend(false))redraw=true;
            // A on the last "Mas titulos" card adds the next page to this same list.
            if(play&&view.nav_focus<0&&!rows&&(catalog.entries[selected].kind==xs::EntryKind::VodPage||catalog.entries[selected].kind==xs::EntryKind::SearchPage)){
                extend(true);redraw=true;continue;}
            if(play&&view.nav_focus<0){
                xs::Entry entry=catalog.entries[selected];
                if(entry.kind==xs::EntryKind::Donation){info_page=1;redraw=true;continue;}
                if(entry.kind==xs::EntryKind::About){info_page=2;redraw=true;continue;}
                if(entry.kind==xs::EntryKind::Themes){theme_sel=theme_saved=view.theme_index;oled_saved=view.oled_on;info_page=3;redraw=true;continue;}
                if(entry.kind==xs::EntryKind::LiveSection||entry.kind==xs::EntryKind::Favorites||entry.kind==xs::EntryKind::Resume){
                    history.emplace_back(catalog,selected);catalog={};catalog.title=entry.title;
                    if(entry.kind==xs::EntryKind::LiveSection){for(const auto& e:root_catalog.entries)if(e.kind==xs::EntryKind::Category)catalog.entries.push_back(e);view.active_nav=1;}
                    else if(entry.kind==xs::EntryKind::Favorites){catalog.entries=saved.favorites;view.active_nav=4;}
                    else{catalog=recents();catalog.title=entry.title;}
                    selected=0;redraw=true;continue;
                }
                // Recientes: a series opens its full episode list, positioned on the episode
                // in progress, or on the next one if the last one was finished.
                const bool open_only=catalog.title=="Recientes"||entry.query=="open_series";
                const bool open_and_play=catalog.title=="Inicio"&&entry.query!="open_series";
                if((open_only||open_and_play)&&entry.kind==xs::EntryKind::Episode&&!entry.series_id.empty()&&session){
                    xs::Entry series;series.kind=xs::EntryKind::Asset;series.content_id=entry.series_id;series.program_type="0";
                    series.column_id=entry.column_id;series.title=entry.show.empty()?"Serie":entry.show;series.artwork_cache=entry.artwork_cache;
                    xs::BrowseResult result;xs::trace("recent:open_series");
                    load([&]{result=xs::service_browse(session,series);if(result.ok){if(result.catalog.title.empty())result.catalog.title=series.title;decorate(result.catalog,true);}},"Abriendo "+series.title+"...");status=result.status;
                    if(result.ok&&!result.catalog.entries.empty()){
                        history.emplace_back(std::move(catalog),selected);catalog=std::move(result.catalog);
                        if(catalog.title.empty())catalog.title=series.title;
                        mark_progress(catalog);selected=0;
                        for(size_t i=0;i<catalog.entries.size();++i)if(catalog.entries[i].content_id==entry.content_id)selected=i;
                        const bool done=playback_history.finished(entry.content_id);
                        if(done&&selected+1<catalog.entries.size()){++selected;status="Terminaste el anterior. Siguiente seleccionado; A: reproducir.";}
                        else status=done?"Viste el ultimo episodio disponible.":"Aqui te quedaste. A: continuar; flechas: otros episodios.";
                    }else xs::trace("recent:open_series_failed");
                    redraw=true;
                    if(open_only||catalog.title=="Inicio")continue;
                    entry=catalog.entries[selected]; // play the episode inside its series list
                }
                if(entry.kind==xs::EntryKind::Category||entry.kind==xs::EntryKind::Section||
                   entry.kind==xs::EntryKind::VodCategory||entry.kind==xs::EntryKind::Asset||
                   entry.kind==xs::EntryKind::VodPage||entry.kind==xs::EntryKind::SearchPage){
                    status="Cargando contenido...";view.draw(catalog,selected,status,full_memory);
                    xs::trace("catalog:browse_begin");
                    xs::BrowseResult result;load([&]{result=entry.kind==xs::EntryKind::Category?xs::service_channels(session,entry.column_id):entry.kind==xs::EntryKind::Asset&&entry.season_ids.size()>1?load_seasons(entry):xs::service_browse(session,entry);
                        if(result.ok)group_seasons(result.catalog);
                        if(result.ok&&entry.kind==xs::EntryKind::Asset){if(result.catalog.title.empty())result.catalog.title=entry.title;decorate(result.catalog,entry.program_type=="0");}},"Cargando "+entry.title+"...");status=result.status;
                    if(result.catalog.title.empty())result.catalog.title=entry.title;
                    xs::trace(result.ok?"catalog:browse_loaded":"catalog:browse_failed");
                    if(result.ok)add_logos(result.catalog.entries);
                    if(result.ok){const bool from_home=catalog.title=="Inicio";history.emplace_back(std::move(catalog),selected);catalog=std::move(result.catalog);selected=0;mark_progress(catalog);
                        if(entry.kind==xs::EntryKind::Asset)selected=resume_index(catalog);
                        if(from_home&&entry.kind==xs::EntryKind::Section)view.active_nav=entry.program_type=="1"?2:3;}
                }else if(!full_memory)status="Abre hbmenu manteniendo R sobre un juego para probar el video.";
                else{
                    int variant=0;double start=0,speed=playback_history.speed,volume=playback_history.volume;bool auto_next=playback_history.auto_next,keep_paused=false;
                    int auto_reloads=0;Uint32 last_auto_reload=0;std::string subtitle_language;
                    std::vector<size_t> queue;
                    for(size_t i=0;i<catalog.entries.size();++i)if(catalog.entries[i].kind==entry.kind&&(entry.series_id.empty()||catalog.entries[i].series_id==entry.series_id))queue.push_back(i);
                    bool continue_playback=true;
                    while(continue_playback){continue_playback=false;const auto current=catalog.entries[selected];
                        std::string source=current.source;std::vector<std::pair<std::string,std::string>> headers;
                        xs::PlaybackOptions options;options.font=view.font;options.heading=view.font_heading();options.small=view.font_small();options.tiny=view.font_tiny();options.accent=view.c_accent;options.strong=view.c_strong;options.panel=view.c_panel;options.picked=view.c_picked;options.line=view.c_line;const std::string show=!current.show.empty()?current.show:(current.kind==xs::EntryKind::Episode&&catalog.title!="Recientes"&&catalog.title!="Favoritos"&&catalog.title!="Inicio"&&catalog.title!="Mi lista")?catalog.title:"";
                        options.title=show.empty()||current.title.rfind("Reproducir: ",0)==0?current.title:show+" | "+current.title;
                        options.variant=variant;options.start=start>0?start:current.kind==xs::EntryKind::Episode?playback_history.position(current.content_id):0;options.speed=speed;options.volume=volume;options.auto_next=auto_next;options.paused=keep_paused;
                        options.preferred_subtitle=subtitle_language;options.auto_reloads=auto_reloads;options.last_auto_reload=last_auto_reload;
                        if(current.kind==xs::EntryKind::Channel||current.kind==xs::EntryKind::Episode){
                            status="Solicitando fuente del video...";view.draw(catalog,selected,status,full_memory);
                            xs::SourceResult result;xs::trace("catalog:source_begin");load([&]{result=xs::service_source(session,current,variant);},"Preparando reproduccion...");status=result.status;
                            xs::trace(result.ok?"catalog:source_received":"catalog:source_unavailable");
                            source=result.ok?std::move(result.source):"";headers=std::move(result.headers);options.variants=std::move(result.variants);
                            const auto subtitles=result.subtitles;
                            for(const auto& sub:subtitles)options.subtitles.push_back(sub.language);
                            options.subtitle_loader=[session,subtitles](size_t i,std::string& data,std::string& error){
                                return i<subtitles.size()&&xs::service_subtitle(session,subtitles[i],data,error);
                            };
                        }
                        for(size_t i=0;i<queue.size();++i){options.items.push_back(catalog.entries[queue[i]].title);if(queue[i]==selected)options.item=static_cast<int>(i);}
                        if(!source.empty()){
                            xs::PlaybackOutcome outcome;status=xs::play(source,view.renderer,headers,options,&outcome);xs::trace("main:video_returned");
                            speed=outcome.speed;volume=outcome.volume;auto_next=outcome.auto_next;subtitle_language=outcome.subtitle_language;
                            xs::Entry remembered=current;remembered.display_title.clear();remembered.badge.clear();
                            if(remembered.kind==xs::EntryKind::Episode&&remembered.show.empty())remembered.show=show;
                            if(status.empty()&&(outcome.position>3||outcome.ended)&&!saved.remember(remembered))xs::trace("catalog:recent_save_failed");
                            if(status.empty()&&!playback_history.save(current.kind==xs::EntryKind::Episode?current.content_id:"",outcome.position,outcome.speed,outcome.volume,outcome.auto_next,outcome.ended,outcome.duration))xs::trace((std::string("play:history_save_failed stage=")+playback_history.last_error).c_str());
                            if(outcome.ended&&auto_next&&!current.series_id.empty()&&static_cast<size_t>(options.item+1)<queue.size())outcome.next_item=options.item+1;
                            if(outcome.auto_reloaded){++auto_reloads;last_auto_reload=SDL_GetTicks();}
                            if(outcome.next_variant>=0){variant=outcome.next_variant;start=outcome.position;keep_paused=outcome.paused;continue_playback=true;}
                            else if(outcome.next_item>=0&&static_cast<size_t>(outcome.next_item)<queue.size()){
                                selected=queue[outcome.next_item];variant=0;start=0;keep_paused=false;continue_playback=true;auto_reloads=0;last_auto_reload=0;
                            }
                            if(status.empty())status="Video finalizado. A: reproducir; X: buscar.";
                        }
                    }
                    // Refresh the minute shown on each card after watching from Recientes.
                    if(catalog.title=="Recientes"){const std::string id=catalog.entries[selected].content_id;catalog=recents();selected=0;
                        for(size_t i=0;i<catalog.entries.size();++i)if(catalog.entries[i].content_id==id)selected=i;}
                    else if(catalog.title=="Inicio"){catalog=home();selected=std::min(selected,catalog.entries.empty()?0:catalog.entries.size()-1);}
                    else mark_progress(catalog);

                }
                redraw=true;
            }
        }
        if(reload){std::ifstream file(path);catalog=xs::read_m3u(file);selected=0;history.clear();
            status=file.is_open()?"Lista local recargada.":"No se pudo abrir catalog.m3u.";redraw=true;}
        SDL_Delay(10);
    }
    {std::lock_guard<std::mutex> lock(preview_mutex);preview_stop=true;preview_jobs.clear();}preview_wake.notify_all();preview_worker.join();
    xs::trace("main:close_view");view.close();
#ifdef __SWITCH__
    if(romfs)romfsExit();
    if(network)socketExit();
#endif
    xs::trace("main:exit");return 0;
}
