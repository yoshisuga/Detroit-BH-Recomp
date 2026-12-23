# Written by `recomp modules`: the game's DLLs that are translated with it (framework/win64/win64.mk,
# MODULES). Change the list with that command; it writes this file again.
MODULES = bink2w64 libexpat libpad libscepad mfc140
bink2w64_FILE = bink2w64.dll
bink2w64_OPTS = --rebase 160000000
libexpat_FILE = libexpat.dll
libexpat_OPTS = --rebase 160100000
libpad_FILE = libpad.dll
libpad_OPTS = --rebase 160200000
libscepad_FILE = libScePad.dll
libscepad_OPTS = --rebase 160300000
mfc140_FILE = mfc140.dll
mfc140_OPTS = --rebase 160400000
