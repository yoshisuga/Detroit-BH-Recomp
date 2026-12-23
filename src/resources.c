// Resources of the loaded images (kernel32's FindResource family), read from the image's own resource directory.
// Detroit keeps the shaders it needs before its shader cache is open in one (SHADERPACK, 11 MB).
#include "rt.h"
#include <string.h>
#include <strings.h>

#define PE_HEADER_OFFSET 0x3C
#define PE_RESOURCE_DIRECTORY 0x98   // DataDirectory[2] of a PE32+ image: rva, then size
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814
enum { DIRECTORY_SIZE = 16, ENTRY_SIZE = 8 };
#define IS_NAME_OR_SUBDIRECTORY 0x80000000u

static uint64_t image_of(uint64_t module) {
    return module ? module & ~0xFFFFull : gimage_base;
}
// Does a directory entry have this name? A name below 0x10000 is a number, and so is the text "#123".
static int entry_matches(uint64_t root, uint32_t id, uint64_t number, const char *text) {
    if (!text)
        return !(id & IS_NAME_OR_SUBDIRECTORY) && id == number;
    if (!(id & IS_NAME_OR_SUBDIRECTORY))
        return 0;
    uint64_t name = root + (id & ~IS_NAME_OR_SUBDIRECTORY);   // length, then UTF-16
    uint32_t length = rd16(name);
    if (strlen(text) != length)
        return 0;
    for (uint32_t i = 0; i < length; i++) {
        uint32_t ch = rd16(name + 2 + 2ull * i);
        uint32_t want = (uint8_t)text[i];
        ch = ch >= 'a' && ch <= 'z' ? ch - 32 : ch;
        want = want >= 'a' && want <= 'z' ? want - 32 : want;
        if (ch != want)
            return 0;
    }
    return 1;
}
// The entry of one directory level: its offset field, or 0. any: the first entry.
static uint32_t find_entry(uint64_t root, uint32_t directory, uint64_t number, const char *text, int any) {
    uint64_t table = root + directory;
    uint32_t count = rd16(table + 12) + rd16(table + 14);   // named entries, then numbered ones
    if (text && *text == '#') {
        number = strtoull(text + 1, NULL, 10);
        text = NULL;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint64_t entry = table + DIRECTORY_SIZE + (uint64_t)ENTRY_SIZE * i;
        if (any || entry_matches(root, rd32(entry), number, text))
            return rd32(entry + 4);
    }
    return 0;
}
// The IMAGE_RESOURCE_DATA_ENTRY of (type, name) in its first language: what FindResource returns
static uint64_t find_resource(uint64_t module, uint64_t name, const char *name_text, uint64_t type,
                              const char *type_text) {
    uint64_t base = image_of(module);
    if (rd16(base) != 0x5A4D)
        return 0;
    uint32_t rva = rd32(base + rd32(base + PE_HEADER_OFFSET) + PE_RESOURCE_DIRECTORY);
    if (!rva)
        return 0;
    uint64_t root = base + rva;
    uint32_t names = find_entry(root, 0, type, type_text, 0);
    if (!(names & IS_NAME_OR_SUBDIRECTORY))
        return 0;
    uint32_t languages = find_entry(root, names & ~IS_NAME_OR_SUBDIRECTORY, name, name_text, 0);
    if (!(languages & IS_NAME_OR_SUBDIRECTORY))
        return 0;
    uint32_t data = find_entry(root, languages & ~IS_NAME_OR_SUBDIRECTORY, 0, NULL, 1);
    return data ? root + data : 0;
}
static void answer(CPU *c, uint64_t entry) {
    if (!entry)
        set_last_error(ERROR_RESOURCE_NAME_NOT_FOUND);
    RET(entry);
}
void I_kernel32_dll_FindResourceA(CPU *c) {   // (module, name, type)
    answer(c, find_resource(A0, A1, A1 >> 16 ? PTR(A1) : NULL, A2, A2 >> 16 ? PTR(A2) : NULL));
}
static void find_wide(CPU *c, uint64_t name, uint64_t type) {
    char *name_text = name >> 16 ? w16_to_utf8(PTR(name)) : NULL;
    char *type_text = type >> 16 ? w16_to_utf8(PTR(type)) : NULL;
    answer(c, find_resource(A0, name, name_text, type, type_text));
    free(name_text);
    free(type_text);
}
void D_kernel32_dll_FindResourceW(CPU *c) {   // (module, name, type)
    find_wide(c, A1, A2);
}
void I_kernel32_dll_FindResourceExW(CPU *c) {   // (module, type, name, language)
    find_wide(c, A2, A1);
}
void D_kernel32_dll_LoadResource(CPU *c) {   // (module, entry) -> the data
    RET(A1 ? image_of(A0) + rd32(A1) : 0);
}
void D_kernel32_dll_LockResource(CPU *c) {
    RET(A0);
}
void D_kernel32_dll_SizeofResource(CPU *c) {
    RET(A1 ? rd32(A1 + 4) : 0);
}
