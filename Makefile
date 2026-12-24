# Detroit Become Human on Recomp-Framework (framework/, target win64): a 64-bit Windows game recompiled to native arm64 macOS.
#   make gen           translate orig.exe -> gen/*.c
#   make -j8 build     build build/boot
#   make package       build/DetroitBecomeHuman.app
#   make runtime       compile the framework's runtime and src/ without the game (a quick check)
FW        = framework
BUILD     = build
# orig.exe is a link to the player's DetroitBecomeHuman.exe, wrapped in SteamStub 3.1 (no encryption). What is
# translated and loaded is a copy that starts at the game's own entry point (tools/steamstub.py); the app carries it
# as rt_game.image, and rt_game.steam_require_ownership does the ownership check the wrapper did.
ORIG_EXE  = orig.exe
GAME_EXE  = $(BUILD)/DetroitBecomeHuman.exe
APP_NAME  = DetroitBecomeHuman
APP_DISPLAY = Detroit Become Human
BUNDLE_ID = com.nightsight.detroit-become-human-recomp
GAME_SRC  = src/game.c src/game_folder.c src/win32_extra.c src/win32_mfc.c src/aligned_locks.c src/resources.c src/shaders.c src/prepare_shaders.c src/ios_memory.c src/ios_loading.c src/ios_touch.c src/hitches.c src/library_cache.c src/flashes.c src/ios_present.c
NATIVE    = native.txt
PATCHES   = patches.txt
# the game's DLLs that are translated with it: written by `recomp modules`
-include modules.mk
MODULE_EXE = $(ORIG_EXE)
include $(FW)/win64/win64.mk
# iOS (experimental): PLATFORM=ios BUILD=build-ios. There is no Steam client there to ask whether the player owns the
# game, so packaging asks the one on this Mac, and makes no app without its yes. Needs the Mac build (build/boot).
ifeq ($(PLATFORM_IS_IOS),1)
# (on-screen controls: the project's own, src/ios_touch.c, not the framework's IOS_TOUCH_CONTROLS)
$(BUILD)/game/src/ios_loading.o $(BUILD)/game/src/ios_touch.o $(BUILD)/game/src/ios_present.o: CFLAGS += -x objective-c -fobjc-arc
IOS_APP_FLAGS += --resource $(GAME_EXE)
app: ios-owned
ios-owned: $(GAME_EXE)
	@test -x build/boot || { echo "error: build the Mac app first (the ownership check runs on this Mac)"; exit 1; }
	@DETROIT_OWNERSHIP_ONLY=1 build/boot $(GAME_EXE) "$(dir $(shell readlink orig.exe))" >/dev/null 2>&1 \
	    || { echo "error: Steam on this Mac has to be running, signed in to an account that owns the game"; exit 1; }
	@echo "Steam: the game is owned"
.PHONY: ios-owned
endif
$(BUILD)/game/src/hitches.o $(BUILD)/game/src/library_cache.o: CFLAGS += -x objective-c -fobjc-arc
LDFLAGS += -lcompression
# Windows functions the project answers instead of the runtime (src/overrides.h)
GEN_CFLAGS += -include src/overrides.h

$(GAME_EXE): $(ORIG_EXE) tools/steamstub.py
	@mkdir -p $(dir $@)
	python3 -I tools/steamstub.py $(ORIG_EXE) $@
gen: $(GAME_EXE)
APP_FLAGS += --resource $(GAME_EXE)
app: $(GAME_EXE)

build: $(BUILD)/boot
package: app
.PHONY: build package
