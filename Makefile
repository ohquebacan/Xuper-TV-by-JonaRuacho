TARGET := xuperswitch
APP_TITLE := XuperTV NX
APP_AUTHOR := Comunidad XuperTV NX
APP_VERSION := 0.15.0

ifeq ($(strip $(DEVKITPRO)),)
$(error Instala devkitPro y abre su terminal MSYS2; falta DEVKITPRO)
endif
include $(DEVKITPRO)/libnx/switch_rules

PKG_CONFIG := $(DEVKITPRO)/portlibs/switch/bin/aarch64-none-elf-pkg-config
PKGS := mpv sdl2 SDL2_ttf libcurl
PKG_OK := $(shell $(PKG_CONFIG) --exists $(PKGS) 2>/dev/null && echo yes)
ifneq ($(PKG_OK),yes)
$(error Faltan SDL2 o libmpv para Switch; consulta BUILD.md. No sirven bibliotecas de Windows/Linux)
endif
# TMDB key for the Inicio banner (GitHub secret TMDB_API_KEY); empty = no TMDB.
TMDB_KEY ?=
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CXXFLAGS := -std=c++17 -O2 -g -Wall -Wextra -fno-rtti -fno-exceptions $(ARCH) \
    -D__SWITCH__ -DXS_TMDB_KEY=\"$(TMDB_KEY)\" -Iinclude -Iinclude/vendor -I$(DEVKITPRO)/libnx/include \
    $(shell $(PKG_CONFIG) --cflags $(PKGS))
LDFLAGS := $(ARCH) -specs=$(DEVKITPRO)/libnx/switch.specs \
    -L$(DEVKITPRO)/libnx/lib -Wl,-Map,$(TARGET).map
LIBS := $(shell $(PKG_CONFIG) --static --libs $(PKGS)) -lpng16 -ljpeg -lwebp -lnx
OBJECTS := build/main.o build/catalog.o build/player.o build/codec.o build/ranger_codec.o build/service.o build/view.o build/artwork.o build/trace.o build/logos.o build/tmdb.o
NROFLAGS := --nacp=$(TARGET).nacp --icon=icon.jpg --romfsdir=romfs
.DEFAULT_GOAL := all
.PHONY: all clean
all: $(TARGET).nro
$(TARGET).nro: $(TARGET).elf $(TARGET).nacp icon.jpg
$(TARGET).nacp: Makefile
$(TARGET).elf: $(OBJECTS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJECTS) $(LIBS)
build/%.o: source/%.cpp include/catalog.hpp include/player.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
clean:
	rm -rf build $(TARGET).nro $(TARGET).nacp $(TARGET).elf $(TARGET).map
-include $(OBJECTS:.o=.d)
