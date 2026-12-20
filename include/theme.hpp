#pragma once
// Temas OQB: las mismas paletas que OQB Updater 6.1.0 y Nexus Bacan, para que
// XuperTV NX sea de la misma familia. El orden es el indice que se guarda en
// tema.txt: los temas nuevos van al final.
#include <SDL.h>
#include <cstdio>
#include <cstdint>
#include <sys/stat.h>
namespace xs {
struct ThemeDef { const char* name; uint32_t bg,panel,line,accent,strong; };
inline constexpr ThemeDef themes[]={
    {"Verde OQB",0x0B0F0A,0x121711,0x2A3327,0x9DEA9A,0x34D583},
    {"Ambar",0x100E08,0x1B170E,0x2A2416,0xFFD25A,0xFFD25A},
    {"Bosque",0x0F1513,0x0B2A23,0x1F3A33,0xE7FE25,0xE7FE25},
    {"Grafito",0x0E0F11,0x18191C,0x25282D,0xA9B8C8,0xA9B8C8},
    {"Amatista",0x0F0D12,0x18151D,0x2A2531,0xC0A8EE,0xC0A8EE},
    {"Rojo",0x0E0E0E,0x191919,0x262626,0xF0364C,0xE0213A},
    {"Neon",0x08060B,0x15121A,0x26202E,0xD0FF00,0xD0FF00},
    {"Lima",0x000000,0x141414,0x232323,0xCCFF00,0xCCFF00},
    {"Oscuro",0x0E0E0F,0x19191B,0x26262A,0xF2F2F2,0xE4A14B},
    {"Miami",0x0B0F2B,0x151A3D,0x272D5C,0x00F0FF,0xFF5CA8},
};
inline constexpr int theme_count=static_cast<int>(sizeof(themes)/sizeof(themes[0]));
inline SDL_Color hex(uint32_t c){return {static_cast<Uint8>(c>>16&0xFF),static_cast<Uint8>(c>>8&0xFF),static_cast<Uint8>(c&0xFF),255};}
// mezcla(a, b, p) = a + (b - a) * p, canal por canal.
inline SDL_Color mix(SDL_Color a,SDL_Color b,float p){
    auto m=[p](Uint8 x,Uint8 y){return static_cast<Uint8>(x+(static_cast<int>(y)-x)*p+0.5f);};
    return {m(a.r,b.r),m(a.g,b.g),m(a.b,b.b),255};}
// The colours one theme gives, with the OLED (pure black) preference applied.
struct Palette { SDL_Color bg,panel,line,accent,strong; bool two_accents; };
inline Palette palette(int index,bool oled){
    const ThemeDef& t=themes[index>=0&&index<theme_count?index:0];
    Palette p{hex(t.bg),hex(t.panel),hex(t.line),hex(t.accent),hex(t.strong),t.accent!=t.strong};
    if(oled){p.bg={0,0,0,255};p.panel=mix(p.panel,{0,0,0,255},0.35f);}
    return p;
}
#ifdef __SWITCH__
inline constexpr const char* theme_dir="sdmc:/config/xupertv-nx";
inline constexpr const char* theme_path="sdmc:/config/xupertv-nx/tema.txt";
inline constexpr const char* oled_path="sdmc:/config/xupertv-nx/oled.txt";
#else
inline constexpr const char* theme_dir=".";
inline constexpr const char* theme_path="tema.txt";
inline constexpr const char* oled_path="oled.txt";
#endif
// Missing or invalid file: theme 6, Neon (the one Emilio picked as default), and OLED off.
inline constexpr int default_theme=6;
inline int load_theme(){int i=default_theme;if(FILE* f=std::fopen(theme_path,"r")){if(std::fscanf(f,"%d",&i)!=1)i=default_theme;std::fclose(f);}return i>=0&&i<theme_count?i:default_theme;}
inline bool load_oled(){int v=0;if(FILE* f=std::fopen(oled_path,"r")){if(std::fscanf(f,"%d",&v)!=1)v=0;std::fclose(f);}return v==1;}
inline bool save_theme(int index,bool oled){
#ifdef __SWITCH__
    mkdir("sdmc:/config",0777);mkdir(theme_dir,0777);
#endif
    FILE* f=std::fopen(theme_path,"w");if(!f)return false;std::fprintf(f,"%d\n",index);std::fclose(f);
    if(oled){FILE* o=std::fopen(oled_path,"w");if(!o)return false;std::fputs("1\n",o);std::fclose(o);}
    else std::remove(oled_path);
    return true;
}
}
