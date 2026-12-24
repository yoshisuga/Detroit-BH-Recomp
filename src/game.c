// Detroit Become Human on Recomp-Framework's win64 target: the game's settings (see framework/win64/runtime/game.h). Every name
// the runtime needs for this game comes from here.
#include "game.h"

int detroit_start_check(void);   // game_folder.c

const RtGame rt_game = {
    .name = "Detroit Become Human",
    .exe = "DetroitBecomeHuman.exe",                         // the Windows executable in the game folder
    .win_dir = "C:\\Games\\DetroitBecomeHuman",     // where the game believes it is installed (no trailing backslash)
    .data_name = "detroit-become-human-recomp",                  // ~/Library/Application Support/detroit-become-human-recomp: other drives, saves, settings
    .log_name = "DetroitBecomeHuman-recomp",        // ~/Library/Logs/DetroitBecomeHuman-recomp.log
    .env_prefix = "DETROITBECOMEHUMAN",           // DETROITBECOMEHUMAN_GAME_DIR, DETROITBECOMEHUMAN_STEAM_OFFLINE, DETROITBECOMEHUMAN_CLOUD ...
    .steam_folder = "Detroit Become Human",       // steamapps/common/Detroit Become Human, for finding the game
    .steam_app_id = 1222140,         // the game's Steam app ID (0: no Steam)
    .relaunch_prefix = "DetroitBecomeHuman",        // the game starting an exe named DetroitBecomeHuman* relaunches the app
    .computer_name = "MAC",
    // The exe is wrapped in SteamStub, whose loader needs Steam's Windows client: the app carries a copy that starts
    // at the game's own entry point (tools/steamstub.py, made at build time from the player's file) and loads it
    // instead. Its SHA-256 is that of the copy made from the supported release (Steam build 12158144).
    .image = "DetroitBecomeHuman.exe",
    .exe_sha256 = "c07a6be20acf998d3277b618cd333d0120e12312c7aa18fad5cb13c501c7247d",
    .steam_build = "12158144",
    // what SteamStub checked: the game only starts with Steam for Mac running and signed in to an account that owns it
    // (iOS has no Steam client: there the build does the check, on the Mac: Makefile, ios-owned)
#ifndef HOST_IOS
    .steam_require_ownership = 1,
#endif
    // the game runs in a folder of its own, so the Steam folder is never written to (game_folder.c)
    .start_check = detroit_start_check,
};
