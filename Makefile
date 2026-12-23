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
GAME_SRC  = src/game.c src/game_folder.c src/win32_extra.c src/win32_mfc.c src/aligned_locks.c src/resources.c src/shaders.c
NATIVE    = native.txt
PATCHES   = patches.txt
# the game's DLLs that are translated with it: written by `recomp modules`
-include modules.mk
MODULE_EXE = $(ORIG_EXE)
include $(FW)/win64/win64.mk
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
