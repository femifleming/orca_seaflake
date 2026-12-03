# Orca Seaflake for Teletype: the Mac app (emulator + flasher + help)
#
#   make            build the C core (libseaflake-emu.a) and the Swift app binary
#   make app        build "Orca Seaflake TT.app" (hex, instructions and operator tables inside)
#   make install    copy the app to /Applications
#   make test       run the engine tests (emu/test_seaflake.c)
#   make app-universal  the app for Apple silicon + Intel
#   make sdl        the SDL2 emulator (orca-seaflake-tt): the Windows (MSYS2 MinGW) and Linux app,
#                   also builds on a Mac; needs sdl2 (+ alsa on Linux)
#   make sdl-dist   that emulator in dist-sdl/ with the firmware, help tables, manual and readme
#   make shot       the same SDL program as a render tool (seaflake-shot --shot out.bmp patch.orca ms [view])
#
# The Mac app is SwiftUI (App.swift, Flash.swift) over the firmware's own C code:
# tt_emu.c replaces module/main.c + flash.c, everything else is the module's.
# main.c + midi_port.c are the SDL front end for Windows and Linux.

ROOT = ..
CC ?= cc
CFLAGS = -std=gnu99 -O2 -g -Wall -Wno-unused-function -Wno-unused-variable \
	-Wno-unused-but-set-variable -Wno-sign-compare -Wno-missing-braces \
	-Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -fno-common \
	-Ishim -I$(ROOT)/src -I$(ROOT)/module -I$(ROOT)/libavr32/src

TT_SRC = $(filter-out $(ROOT)/src/match_token.c,$(wildcard $(ROOT)/src/*.c)) \
	$(wildcard $(ROOT)/src/ops/*.c) $(wildcard $(ROOT)/src/seaflake/*.c) \
	$(addprefix $(ROOT)/module/,edit_mode.c grid.c seaflake_help.c line_editor.c \
		live_mode.c pattern_mode.c preset_r_mode.c preset_w_mode.c seaflake_mode.c sf_ui.c dream.c) \
	$(addprefix $(ROOT)/libavr32/src/,font.c kbd.c music.c random.c region.c \
		timers.c util.c euclidean/data.c euclidean/euclidean.c)
CORE_SRC = $(sort $(TT_SRC) $(ROOT)/src/scanner.c) tt_emu.c
HDRS = $(wildcard *.h shim/*.h $(ROOT)/src/seaflake/*.h $(ROOT)/module/*.h)
DOCS = $(ROOT)/docs/manual

APP = Orca Seaflake TT.app
ARCH ?= arm64
SWIFT = swiftc -O -parse-as-library -target $(ARCH)-apple-macos13.0
ifeq ($(OS),Windows_NT)
  EXE = .exe
endif
UNAME := $(shell uname -s 2>/dev/null)

all: seaflake-tt

$(ROOT)/src/scanner.c: $(ROOT)/src/scanner.rl
	ragel -C -G2 $< -o $@

# the C core, one object per source, into build/
build/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

CORE_OBJ = $(patsubst %.c,build/%.o,$(subst ../,root/,$(CORE_SRC)))
build/root/%.o: $(ROOT)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

libseaflake-emu.a: $(ROOT)/src/scanner.c $(CORE_OBJ)
	rm -f $@
	ar rcs $@ $(CORE_OBJ)

# the Mac app for both architectures: the C core and the Swift binary per arch, then lipo
universal: $(ROOT)/src/scanner.c
	$(MAKE) arch-build ARCH=arm64
	$(MAKE) arch-build ARCH=x86_64
	lipo -create -output seaflake-tt build/arm64/seaflake-tt build/x86_64/seaflake-tt
	lipo -archs seaflake-tt
ARCH_OBJ = $(patsubst %.c,build/$(ARCH)/%.o,$(subst ../,root/,$(CORE_SRC)))
build/$(ARCH)/root/%.o: $(ROOT)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -arch $(ARCH) -mmacosx-version-min=11.0 -c $< -o $@
build/$(ARCH)/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -arch $(ARCH) -mmacosx-version-min=11.0 -c $< -o $@
arch-build: $(ROOT)/src/scanner.c $(ARCH_OBJ)
	rm -f build/$(ARCH)/libseaflake-emu.a
	ar rcs build/$(ARCH)/libseaflake-emu.a $(ARCH_OBJ)
	$(SWIFT) -import-objc-header bridge.h -I. -I$(ROOT)/src -o build/$(ARCH)/seaflake-tt App.swift Flash.swift \
		build/$(ARCH)/libseaflake-emu.a -framework CoreMIDI -framework CoreFoundation -framework IOKit

seaflake-tt: libseaflake-emu.a App.swift Flash.swift bridge.h tt_emu.h
	$(SWIFT) -import-objc-header bridge.h -I. -I$(ROOT)/src -o $@ App.swift Flash.swift \
		libseaflake-emu.a -framework CoreMIDI -framework CoreFoundation -framework IOKit

test_seaflake: test_seaflake.c $(CORE_SRC) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(CORE_SRC) test_seaflake.c

test: test_seaflake
	./test_seaflake

# the SDL front end (main.c + midi_port.c): the Windows and Linux app, and --shot renders of the OLED (docs)
ifeq ($(OS),Windows_NT)
  # MSYS2 MinGW-w64: one self-contained .exe (SDL2 linked statically), a GUI program
  SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
  SDL_LIBS := -static $(shell pkg-config --static --libs sdl2) -lwinmm -mwindows
else ifeq ($(UNAME),Darwin)
  SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null || echo -I/opt/homebrew/include/SDL2 -D_THREAD_SAFE)
  SDL_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null || echo -L/opt/homebrew/lib -lSDL2) -framework CoreMIDI -framework CoreFoundation
else
  SDL_CFLAGS := $(shell pkg-config --cflags sdl2 alsa)
  SDL_LIBS := $(shell pkg-config --libs sdl2 alsa) -lm
endif
SDL_SRC = main.c midi_port.c
SDL_BIN = orca-seaflake-tt$(EXE)

sdl: $(SDL_BIN)
$(SDL_BIN): $(ROOT)/src/scanner.c $(CORE_SRC) $(SDL_SRC) $(HDRS)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(CORE_SRC) $(SDL_SRC) $(SDL_LIBS)

shot: seaflake-shot
seaflake-shot: $(SDL_BIN)
	cp $(SDL_BIN) seaflake-shot$(EXE)

# the folder the Windows / Linux packages are made from
SDL_DIST = dist-sdl/Orca Seaflake TT
sdl-dist: $(SDL_BIN)
	rm -rf dist-sdl
	mkdir -p "$(SDL_DIST)"
	cp $(SDL_BIN) "$(SDL_DIST)/"
	cp $(ROOT)/dist/orca-seaflake-teletype.hex $(ROOT)/dist/orca-seaflake-teletype.hex.sha256 "$(SDL_DIST)/"
	cp $(DOCS)/flashing.txt $(DOCS)/ops.tsv $(DOCS)/keys.tsv "$(SDL_DIST)/"
	cp "$(DOCS)/Orca Seaflake TT Manual.pdf" $(ROOT)/LICENSE "$(SDL_DIST)/"
	cp README-sdl.txt "$(SDL_DIST)/README.txt"

app: seaflake-tt
	rm -rf "$(APP)"
	mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp seaflake-tt "$(APP)/Contents/MacOS/Orca Seaflake TT"
	cp Info.plist "$(APP)/Contents/Info.plist"
	cp icon.icns "$(APP)/Contents/Resources/icon.icns"
	cp $(ROOT)/dist/orca-seaflake-teletype.hex "$(APP)/Contents/Resources/"
	cp $(ROOT)/dist/orca-seaflake-teletype.hex.sha256 "$(APP)/Contents/Resources/"
	cp $(DOCS)/flashing.txt $(DOCS)/ops.tsv $(DOCS)/keys.tsv "$(APP)/Contents/Resources/"
	codesign --force --deep -s - "$(APP)"

# the app with the universal binary (seaflake-tt from make universal is not rebuilt)
app-universal: universal
	$(MAKE) app -o seaflake-tt

install: app
	rm -rf "/Applications/$(APP)"
	cp -R "$(APP)" /Applications/

clean:
	rm -rf build libseaflake-emu.a seaflake-tt seaflake-emu seaflake-shot$(EXE) $(SDL_BIN) dist-sdl test_seaflake "$(APP)" *.dSYM

.PHONY: all app install clean test shot sdl sdl-dist universal arch-build app-universal
