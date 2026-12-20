#pragma once
#include "catalog.hpp"
#include "artwork.hpp"
#include "theme.hpp"
#include <SDL.h>
#include <SDL_ttf.h>
#include <string>
#include <memory>
#include <vector>
#include <utility>
#include <initializer_list>
namespace xs {
class View {
public:
    SDL_Window* window=nullptr;SDL_Renderer* renderer=nullptr;TTF_Font* font=nullptr;
    // nav_focus: tab with focus in the top bar (-1 when focus is on the content).
    int nav_focus=-1,active_nav=0;bool favorite=false;
    int wish_state=-1; // Mi lista button: -1 hidden, 0 add, 1 already saved
    bool open(std::string& error);
    void draw(const Catalog& catalog,size_t selected,const std::string& status,bool full_memory);
    void splash(const std::string& status);
    void donation(); // Apoyar: datos de include/support_info.hpp
    void about();    // Acerca de: version y creditos
    void themes(int selected,int current); // Temas: grid of OQB palettes, applied live
    // OQB theme (include/theme.hpp). The c_* copies feed the video player overlay.
    void set_theme(int index,bool oled);
    int theme_index=0;bool oled_on=false;
    int donation_popup=-1; // donation invite over the screen: seconds until it can close, -1 hidden
    void draw_donation_popup();
    int hero_index=0,hero_count=0; // Inicio banner: which featured title, and how many (dots)
    SDL_Color c_accent{},c_strong{},c_panel{},c_picked{},c_line{};
    bool poll_images(){return images&&images->poll();}
    bool detail_page(const Catalog& catalog)const; // series / movie page (episodes of one title)
    int columns(const Catalog& catalog)const;
    int page_size(const Catalog& catalog)const;
    // Next selection for a d-pad move; -1 means "move up into the tab bar".
    long move(const Catalog& catalog,size_t selected,int dx,int dy)const;
    static constexpr int tab_count=7;
    // -21 newest episode (series page); -20 favorite / Mi lista action; -2..-8 tabs; -1 no hit; >=0 catalogue index. Uses the last draw.
    int hit(const Catalog& catalog,size_t selected,int x,int y)const;
    TTF_Font* font_heading()const{return heading;}TTF_Font* font_small()const{return small;}TTF_Font* font_tiny()const{return tiny;}
    void close();~View(){close();}
private:
    TTF_Font *small=nullptr,*large=nullptr,*heading=nullptr,*display=nullptr,*tiny=nullptr,*title=nullptr,*mono=nullptr;
    std::unique_ptr<Artwork> images;
    SDL_Rect tabs[tab_count]{};
    std::vector<std::pair<SDL_Rect,int>> hits;
    void text(int x,int y,const std::string& message,SDL_Color color,int width=1160,TTF_Font* type=nullptr,int max_height=0);
    int text_width(const std::string& message,TTF_Font* type);
    void rect(SDL_Rect r,SDL_Color color);
    void round(SDL_Rect r,int radius,SDL_Color color);
    void glow(SDL_Rect r,int radius);
    void progress_bar(SDL_Rect r,double value,SDL_Color fill);
    void background();void brand(int x,int y,bool big=false);int brand_width(bool big=false);
    int glyph(int x,int y,const char* key);
    void top_bar(bool overlay);
    void footer(const std::string& status,std::initializer_list<std::pair<const char*,const char*>> hints);
    void draw_home(const Catalog& c,size_t selected);
    void fill_circle(int cx,int cy,int r,SDL_Color color);
    void draw_tile(const Entry& e,SDL_Rect r,bool chosen,size_t index);
    void draw_poster(const Entry& e,SDL_Rect r,bool chosen,bool badge);
    void draw_card(int kind,const Entry& e,SDL_Rect r,bool chosen,size_t index);
    void draw_live(const Catalog& c,size_t selected);
    void draw_detail(const Catalog& c,size_t selected);
    void draw_category(const Entry& e,SDL_Rect r,bool chosen);
    int text_height(const std::string& message,TTF_Font* type,int width);
    void draw_hero(const Catalog& c,size_t start,size_t len,size_t selected,int top,bool content);
    void draw_grid(const Catalog& c,size_t selected,bool full_memory);
    void draw_wide_card(const Entry& e,SDL_Rect r,bool chosen);
    bool image(const std::string& url,const std::string& key,SDL_Rect bounds,bool cover=false);
    bool poster_image(const Entry& entry,SDL_Rect bounds);
};
}
