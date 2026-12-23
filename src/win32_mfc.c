// What Microsoft's MFC (the game folder's mfc140.dll, translated with the game) needs from Windows and the framework's
// runtime doesn't have. The game only uses MFC for its application object, so this covers MFC's start-up, not its
// windows, menus or dialogs. Text is treated as single-byte: the code page is 1252.
#include "rt.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define CRT(set, name) void I_api_ms_win_crt_##set##_l1_1_0_dll_##name(CPU *c)
#define K32(name) void I_kernel32_dll_##name(CPU *c)
#define USER(name) void I_user32_dll_##name(CPU *c)
#define SHLW(name) void I_shlwapi_dll_##name(CPU *c)
enum { CRT_EINVAL = 22, CRT_ERANGE = 34 };

static int lower(int ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
}
static int upper(int ch) {
    return ch >= 'a' && ch <= 'z' ? ch - 32 : ch;
}
static uint64_t order(int value) {
    return (uint32_t)((value > 0) - (value < 0));
}

// ---------------- shlwapi paths ----------------
SHLW(PathFindExtensionA) {   // the last ".xyz" of the file name, else the end of the path
    char *path = PTR(A0);
    char *dot = NULL;
    char *cursor = path;
    for (; path && *cursor; cursor++) {
        if (*cursor == '.')
            dot = cursor;
        else if (*cursor == '\\' || *cursor == ' ')
            dot = NULL;
    }
    RET(G(dot ? dot : cursor));
}
SHLW(PathFindFileNameA) {
    char *path = PTR(A0);
    char *name = path;
    for (char *cursor = path; path && *cursor; cursor++)
        if ((*cursor == '\\' || *cursor == ':' || *cursor == '/') && cursor[1] && cursor[1] != '\\' && cursor[1] != '/')
            name = cursor + 1;
    RET(G(name));
}
SHLW(PathRemoveExtensionA) {
    I_shlwapi_dll_PathFindExtensionA(c);
    *(char *)PTR(c->rax) = 0;
}
SHLW(PathIsUNCA) {
    const char *path = PTR(A0);
    RET(path && path[0] == '\\' && path[1] == '\\');
}
SHLW(PathStripToRootA) {
    char *path = PTR(A0);
    if (path && path[0] && path[1] == ':') {
        path[path[2] == '\\' ? 3 : 2] = 0;
        RET(1);
        return;
    }
    if (path)
        *path = 0;
    RET(0);
}

// ---------------- multibyte strings ----------------
CRT(multibyte, _ismbblead) { RET(0); }
CRT(multibyte, _ismbcspace) { RET(A0 == ' ' || (A0 >= 9 && A0 <= 13)); }
CRT(multibyte, _ismbcdigit) { RET(A0 >= '0' && A0 <= '9'); }
CRT(multibyte, _ismbcalpha) { RET(lower((int)A0) >= 'a' && lower((int)A0) <= 'z'); }
CRT(multibyte, _ismbcalnum) { RET((A0 >= '0' && A0 <= '9') || (lower((int)A0) >= 'a' && lower((int)A0) <= 'z')); }
CRT(multibyte, _ismbcprint) { RET(A0 >= 32 && A0 != 127 && A0 < 256); }
CRT(multibyte, _mbctolower) { RET(lower((int)A0)); }
CRT(multibyte, _mbctoupper) { RET(upper((int)A0)); }
CRT(multibyte, _mbschr) { RET(G(strchr(PTR(A0), (int)(A1 & 0xFF)))); }
CRT(multibyte, _mbsrchr) { RET(G(strrchr(PTR(A0), (int)(A1 & 0xFF)))); }
CRT(multibyte, _mbsstr) { RET(G(strstr(PTR(A0), PTR(A1)))); }
CRT(multibyte, _mbscmp) { RET(order(strcmp(PTR(A0), PTR(A1)))); }
CRT(multibyte, _mbscoll) { RET(order(strcmp(PTR(A0), PTR(A1)))); }
CRT(multibyte, _mbsicmp) { RET(order(strcasecmp(PTR(A0), PTR(A1)))); }
CRT(multibyte, _mbsicoll) { RET(order(strcasecmp(PTR(A0), PTR(A1)))); }
CRT(multibyte, _mbsnbcmp) { RET(order(strncmp(PTR(A0), PTR(A1), A2))); }
CRT(multibyte, _mbsnbicmp) { RET(order(strncasecmp(PTR(A0), PTR(A1), A2))); }
CRT(multibyte, _mbscspn) { RET(strcspn(PTR(A0), PTR(A1))); }
CRT(multibyte, _mbsspn) { RET(strspn(PTR(A0), PTR(A1))); }
CRT(multibyte, _mbsinc) { RET(A0 + 1); }
CRT(multibyte, _mbsdec) { RET(A1 > A0 ? A1 - 1 : 0); }
static uint32_t recase(uint64_t text, uint64_t size, int (*change)(int)) {
    char *cursor = PTR(text);
    if (!cursor || strnlen(cursor, size) >= size)
        return CRT_EINVAL;
    for (; *cursor; cursor++)
        *cursor = (char)change((unsigned char)*cursor);
    return 0;
}
CRT(multibyte, _mbslwr_s) { RET(recase(A0, A1, lower)); }
CRT(multibyte, _mbsupr_s) { RET(recase(A0, A1, upper)); }
CRT(multibyte, _mbsnbcpy_s) {   // (destination, size, source, count); count -1 (_TRUNCATE): what fits
    char *out = PTR(A0);
    size_t size = A1;
    const char *source = PTR(A2);
    size_t count = A3;
    if (!out || !size || !source) {
        RET(CRT_EINVAL);
        return;
    }
    size_t length = strnlen(source, count == (size_t)-1 ? size : count);
    int truncated = length >= size;
    if (truncated && count != (size_t)-1) {
        out[0] = 0;
        RET(CRT_ERANGE);
        return;
    }
    if (truncated)
        length = size - 1;
    memcpy(out, source, length);
    out[length] = 0;
    RET(truncated ? 80 /* STRUNCATE */ : 0);
}
CRT(string, wmemcpy_s) {   // (destination, size, source, count) in characters
    if (A3 && (!A0 || !A2 || A1 < A3)) {
        RET(CRT_EINVAL);
        return;
    }
    memcpy(PTR(A0), PTR(A2), A3 * 2);
    RET(0);
}
CRT(filesystem, _splitpath_s) {   // (path, drive, n, folder, n, name, n, extension, n)
    const char *path = PTR(A0);
    uint64_t outs[4] = { A1, A3, AN(5), AN(7) };
    uint64_t sizes[4] = { A2, AN(4), AN(6), AN(8) };
    const char *folder = path[0] && path[1] == ':' ? path + 2 : path;
    const char *name = folder;
    for (const char *cursor = folder; *cursor; cursor++)
        if (*cursor == '\\' || *cursor == '/')
            name = cursor + 1;
    const char *dot = strrchr(name, '.');
    const char *end = name + strlen(name);
    if (!dot)
        dot = end;
    const char *starts[5] = { path, folder, name, dot, end };
    for (int i = 0; i < 4; i++)
        if (outs[i] && sizes[i])
            snprintf(PTR(outs[i]), sizes[i], "%.*s", (int)(starts[i + 1] - starts[i]), starts[i]);
    RET(0);
}

// ---------------- atoms, activation contexts, profiles ----------------
static char *atoms[1024];
static int atom_count;
static pthread_mutex_t atom_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t atom_of(const char *name, int add) {
    uint32_t atom = 0;
    pthread_mutex_lock(&atom_lock);
    for (int i = 0; i < atom_count && !atom; i++)
        if (!strcasecmp(atoms[i], name))
            atom = 0xC000u + (uint32_t)i;
    if (!atom && add && atom_count < 1024) {
        atoms[atom_count] = strdup(name);
        atom = 0xC000u + (uint32_t)atom_count++;
    }
    pthread_mutex_unlock(&atom_lock);
    return atom;
}
K32(GlobalAddAtomA) { RET(A0 < 0x10000 ? A0 : atom_of(PTR(A0), 1)); }
K32(GlobalFindAtomA) { RET(A0 < 0x10000 ? A0 : atom_of(PTR(A0), 0)); }
K32(GlobalDeleteAtom) { RET(0); }
K32(CreateActCtxW) { RET(1); }
K32(ActivateActCtx) {
    if (A1)
        wr64(A1, 1);
    RET(1);
}
K32(DeactivateActCtx) { RET(1); }
K32(QueryActCtxW) { RET(0); }
K32(FindActCtxSectionStringW) { RET(0); }
K32(GetThreadLocale) { RET(0x409); }
K32(GetSystemDefaultUILanguage) { RET(0x409); }
K32(GetPrivateProfileIntA) { RET(A2); }   // no .ini file has the key: the default
K32(GetPrivateProfileStringA) {
    const char *fallback = A2 ? PTR(A2) : "";
    size_t size = (uint32_t)AN(4);
    if (!A3 || !size) {
        RET(0);
        return;
    }
    snprintf(PTR(A3), size, "%s", fallback);
    RET(strlen(PTR(A3)));
}
K32(IsDBCSLeadByte) { RET(0); }

// ---------------- user32, gdi32: what MFC asks about the screen at start ----------------
USER(GetDialogBaseUnits) { RET(16u << 16 | 8); }
USER(GetMenuCheckMarkDimensions) { RET(15u << 16 | 15); }
USER(CharUpperA) {
    if (A0 < 0x10000) {
        RET(upper((int)A0));
        return;
    }
    recase(A0, (uint64_t)-1 >> 1, upper);
    RET(A0);
}
USER(CharNextA) { RET(*(char *)PTR(A0) ? A0 + 1 : A0); }
void I_uxtheme_dll_IsAppThemed(CPU *c) { RET(0); }
