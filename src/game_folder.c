// The folder the game runs in. Detroit writes its settings (GraphicOptions.JSON, WindowInfo.JSON) and its Vulkan
// pipeline cache next to its executable. So that the player's Steam folder is never changed, the game runs in a folder
// of its own, <data folder>/game: links to the installed game's files, and real files for what the game writes.
#include "game.h"
#include "rt.h"
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <copyfile.h>

int rt_relaunch(int nargs, char **args);   // boot.c

static char run_folder[PATH_MAX];

static int has_file(const char *folder, const char *name) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    return access(path, R_OK) == 0;
}
static int is_installed_game(const char *folder) {
    return *folder && strcmp(folder, run_folder) && has_file(folder, rt_game.exe) && has_file(folder, "BigFile_PC.idx");
}

// Links every file of `from` into `to`. Names the game writes are left out, and so are the "._" files macOS puts on
// drives without extended attributes.
static void link_files(const char *from, const char *to) {
    static const char *const written_by_game[] = { "GraphicOptions.JSON", "WindowInfo.JSON", "VkPipelineCache.bin",
                                                   "VkPipelineCache.bak", "ShaderPipelineCreationStats.txt" };
    mkdir(to, 0755);
    DIR *dir = opendir(from);
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.')
            continue;
        int skip = 0;
        for (size_t i = 0; i < sizeof written_by_game / sizeof *written_by_game; i++)
            skip |= !strcasecmp(entry->d_name, written_by_game[i]);
        if (skip)
            continue;
        char source[PATH_MAX];
        char link[PATH_MAX];
        char current[PATH_MAX];
        struct stat info;
        snprintf(source, sizeof source, "%s/%s", from, entry->d_name);
        snprintf(link, sizeof link, "%s/%s", to, entry->d_name);
        if (stat(source, &info) || !S_ISREG(info.st_mode))
            continue;
        ssize_t length = readlink(link, current, sizeof current - 1);
        if (length >= 0) {
            current[length] = 0;
            if (!strcmp(current, source))
                continue;
            unlink(link);
        }
        symlink(source, link);   // (a real file of that name is one the game made: it stays)
    }
    closedir(dir);
}

#ifndef HOST_IOS
// The game in the libraries of Steam for Mac, external drives included (libraryfolders.vdf: "path" "<library>")
static int find_in_steam_libraries(char *out, size_t size) {
    char path[PATH_MAX];
    char line[PATH_MAX + 64];
    snprintf(path, sizeof path, "%s/Library/Application Support/Steam/steamapps/libraryfolders.vdf", getenv("HOME"));
    FILE *file = fopen(path, "r");
    int found = 0;
    while (file && !found && fgets(line, sizeof line, file)) {
        char library[PATH_MAX];
        if (sscanf(line, " \"path\" \"%1023[^\"]\"", library) != 1)
            continue;
        snprintf(out, size, "%s/steamapps/common/%s", library, rt_game.steam_folder);
        found = is_installed_game(out);
    }
    if (file)
        fclose(file);
    return found;
}
#endif

#ifdef HOST_IOS
// On iOS the player copies the game's folder into the app's Documents folder: it, or a folder inside it.
static int find_in_documents(char *out, size_t size) {
    char documents[PATH_MAX];
    snprintf(documents, sizeof documents, "%s/Documents", getenv("HOME"));
    snprintf(out, size, "%s", documents);
    if (is_installed_game(out))
        return 1;
    DIR *dir = opendir(documents);
    struct dirent *entry;
    int found = 0;
    while (dir && !found && (entry = readdir(dir))) {
        if (entry->d_name[0] == '.')
            continue;
        snprintf(out, size, "%s/%s", documents, entry->d_name);
        found = is_installed_game(out);
    }
    if (dir)
        closedir(dir);
    return found;
}
#define find_installed_game find_in_documents
#else
#define find_installed_game find_in_steam_libraries
#endif

// Before main: boot.c takes the game folder from game-dir.txt, which is pointed at the run folder here.
__attribute__((constructor)) static void prepare_run_folder(void) {
    const char *home = getenv("HOME");
    if (!home)
        return;
    char data[PATH_MAX];
    char config[PATH_MAX];
    char source_file[PATH_MAX];
    char source[PATH_MAX] = "";
    snprintf(data, sizeof data, "%s/Library/Application Support/%s", home, rt_game.data_name);
    snprintf(run_folder, sizeof run_folder, "%s/game", data);
    snprintf(config, sizeof config, "%s/game-dir.txt", data);
    snprintf(source_file, sizeof source_file, "%s/installed-game.txt", data);
    // the folder picked by the player (boot.c remembers it in game-dir.txt), the one used last time, or Steam's
    const char *remembered[] = { config, source_file };
    for (size_t i = 0; i < 2 && !is_installed_game(source); i++) {
        source[0] = 0;
        FILE *file = fopen(remembered[i], "r");
        if (file) {
            if (fgets(source, sizeof source, file))
                source[strcspn(source, "\n")] = 0;
            fclose(file);
        }
    }
    if (!is_installed_game(source) && !find_installed_game(source, sizeof source)) {
        unlink(config);   // nothing usable: boot.c asks for the folder
        return;
    }
#ifdef HOST_IOS
    char support[PATH_MAX];   // a new app's Library doesn't have it yet
    snprintf(support, sizeof support, "%s/Library/Application Support", home);
    mkdir(support, 0755);
#endif
    mkdir(data, 0755);
    link_files(source, run_folder);
    char from[PATH_MAX];
    char to[PATH_MAX];
    snprintf(from, sizeof from, "%s/ShaderCache", source);
    snprintf(to, sizeof to, "%s/ShaderCache", run_folder);
    link_files(from, to);
    const char *const files[] = { source_file, config };
    const char *const lines[] = { source, run_folder };
    for (int i = 0; i < 2; i++) {
        FILE *file = fopen(files[i], "w");
        if (file) {
            fprintf(file, "%s\n", lines[i]);
            fclose(file);
        }
    }
}

// rt_game.start_check: the player has just picked the installed game's folder. Start again, in the run folder.
int detroit_start_check(void) {
#ifndef HOST_IOS
    if (getenv("DETROIT_OWNERSHIP_ONLY"))   // the iOS build asks this Mac's Steam (Makefile, ios-owned)
        exit(rt_steam_owned() ? 0 : 1);
#endif
    if (has_file(run_folder, "BigFile_PC.idx"))
        return 1;
    rt_relaunch(0, NULL);
    return 0;
}

// ---------------- the links are never written through ----------------
// Each function that can change a file comes here first, through src/overrides.h. A link that is about to be written
// becomes a file of the run folder's own; a big one (the game's data) stays, and the game is told "access denied".
#define ERROR_ACCESS_DENIED 5
#define MAX_PRIVATE_COPY (64 << 20)
static int own_file(const char *path, int emptied) {
    struct stat link_info;
    struct stat info;
    if (!path || lstat(path, &link_info) || !S_ISLNK(link_info.st_mode))
        return 1;
    if (emptied)
        return unlink(path) == 0;
    char copy[PATH_MAX];
    snprintf(copy, sizeof copy, "%s.copy", path);
    if (stat(path, &info) || info.st_size > MAX_PRIVATE_COPY ||
        copyfile(path, copy, NULL, COPYFILE_DATA) || chmod(copy, 0644) || rename(copy, path)) {
        rt_log("[game] not written: %s belongs to the installed game\n", path);
        return 0;
    }
    rt_log("[game] own copy for writing: %s\n", path);
    return 1;
}
static char *text_of(uint64_t pointer, int wide) {
    return !pointer ? NULL : wide ? w16_to_utf8(PTR(pointer)) : strdup(PTR(pointer));
}
static int own_guest_file(uint64_t name, int wide, int emptied) {
    char *windows = text_of(name, wide);
    char *path = windows ? rt_host_path(windows) : NULL;
    int ok = own_file(path, emptied);
    free(path);
    free(windows);
    return ok;
}
// CreateFile(name, access, share, security, disposition, flags, template)
static int may_create(CPU *c, int wide) {
    enum { CREATE_ALWAYS = 2, TRUNCATE_EXISTING = 5 };
    const uint32_t writes = 0x40000000 | 0x10000000 | 2 | 4;   // GENERIC_WRITE, GENERIC_ALL, WRITE_DATA, APPEND_DATA
    int emptied = (uint32_t)AN(4) == CREATE_ALWAYS || (uint32_t)AN(4) == TRUNCATE_EXISTING;
    if ((!emptied && !((uint32_t)A1 & writes)) || own_guest_file(A0, wide, emptied))
        return 1;
    set_last_error(ERROR_ACCESS_DENIED);
    RET(~0ull);
    return 0;
}
static int may_open(uint64_t name, uint64_t mode, int wide) {
    char *text = text_of(mode, wide);
    int writes = text && strpbrk(text, "wa+");
    int emptied = text && strchr(text, 'w');
    free(text);
    return !writes || own_guest_file(name, wide, emptied);
}
static int may_change(CPU *c, uint64_t name, int wide, int emptied) {
    if (own_guest_file(name, wide, emptied))
        return 1;
    set_last_error(ERROR_ACCESS_DENIED);
    RET(0);
    return 0;
}
#define GUARDED(function, allowed) \
    void I_##function(CPU *c); \
    void D_##function(CPU *c) { \
        if (allowed) \
            I_##function(c); \
    }
#define GUARDED_CRT(name, allowed, refused) \
    void I_api_ms_win_crt_stdio_l1_1_0_dll_##name(CPU *c); \
    void D_api_ms_win_crt_stdio_l1_1_0_dll_##name(CPU *c) { \
        if (allowed) \
            I_api_ms_win_crt_stdio_l1_1_0_dll_##name(c); \
        else \
            RET(refused); \
    }
GUARDED(kernel32_dll_CreateFileA, may_create(c, 0))
GUARDED(kernel32_dll_CreateFileW, may_create(c, 1))
GUARDED(kernel32_dll_CopyFileA, may_change(c, A1, 0, 1))
GUARDED(kernel32_dll_CopyFileW, may_change(c, A1, 1, 1))
GUARDED(kernel32_dll_SetFileAttributesW, may_change(c, A0, 1, 0))
#define EACCES_WINDOWS 13
GUARDED_CRT(fopen, may_open(A0, A1, 0), 0)
GUARDED_CRT(_wfopen, may_open(A0, A1, 1), 0)
GUARDED_CRT(fopen_s, may_open(A1, A2, 0), EACCES_WINDOWS)
GUARDED_CRT(_wfopen_s, may_open(A1, A2, 1), EACCES_WINDOWS)
