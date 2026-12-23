# Detroit Become Human (DetroitBecomeHuman-Recomp)

A static recompilation of Detroit Become Human to native arm64 macOS on
[Recomp-Framework](https://github.com/NightSightProductions/Recomp-Framework) (`framework/`, target `win64`).
Nothing from the game is stored here: the app is built from your own copy.

## Build

```
scripts/build.sh "/path/to/Detroit Become Human"
```

Without a path, the script looks in the Steam library (`steamapps/common/Detroit Become Human`). It checks the game,
translates its code to C, compiles it and packages the app in `build/`.

## Layout

| Path | |
|---|---|
| `Makefile` | The project's settings; the build rules come from `framework/win64/win64.mk` |
| `src/` | The game's settings for the runtime and any native code of the project's own |
| `native.txt`, `patches.txt` | Guest functions and instructions the project replaces with C |
| `recomp.json` | Describes the project to the framework's recomp check (`framework/tests/recomps/check.py`) |
| `driver-patches/` | Changes to KosmicKrisp (Vulkan on Metal), on top of the framework's |
| `scripts/build_driver.sh` | Builds KosmicKrisp from Mesa's source |
| `tools/steamstub.py` | Makes the build copy of the exe that starts without Steam's wrapper (ownership is still checked) |
| `tools/test/` | Tests of the built app, behind the other windows: `run.sh` (one run), `live.sh` (a run driven while it runs), `shot.sh`, `sheet.sh` (pictures), `story.sh` (new game to the first scene), `repeat.sh` (that, several times), `plain.sh` (without logging), `hang.sh`, `debug.sh` (backtrace of a crash); `gen.sh`, `build.sh`; `dis.sh` |

## Notes

- The game runs in `~/Library/Application Support/detroit-become-human-recomp/game`: links to the installed game, and
  files of its own for what it writes. The Steam folder is never written (`src/game_folder.c`).
- `src/overrides.h` sends some of the game's Windows calls to the project's own functions instead of the runtime's:
  locks at odd addresses, embedded resources, `Sleep` on the main thread, opening files for writing.
- Without focus the game slows itself to about 5 fps. In a test script, `focus=1` prevents that; delays are relative.
- **Shader preparation is skipped** (`patches.txt` 140134217 and 14085f972, `src/shaders.c`). At its first start the
  Windows game makes and destroys about 99,000 pipelines to fill the graphics driver's cache. Here that would probably
  take hours (Apple's shader compiler is the limit), so the game is told its cache is good and shaders are compiled when
  they are first drawn, then kept on disk by the driver. First visits to a place stutter. `DETROIT_PREPARE_SHADERS=1`
  in the environment does the full preparation.
- The game's own pipeline cache isn't used (it kept every pipeline in memory, about 0.6 MB each); the driver's cache on
  disk is, and its cache of compiled libraries is bounded (`KK_LIBRARY_CACHE_LIMIT`).
- The lower black bar is one row taller than the game asks: at some window heights a row between it and the picture was
  never drawn.
- Driver switches for finding problems (`driver-patches/0001`): `KK_HANG_DIR=<folder>` saves the shaders of unfinished
  work when the GPU is lost, `KK_GPU_TIMES=1` prints the slowest command buffers.
- `Sleep` uses a timer macOS doesn't lengthen (`src/win32_extra.c`): the game's frame limiter depends on it.
- `GraphicOptions.JSON` in the run folder: `FRAME_RATE_LIMIT` 0 is 30 fps (the game's default here), 1 is 60, 2 none.
