// Windows functions Detroit imports that the framework's runtime doesn't have (yet). Each one overrides the
// translator's weak "unimplemented import" stub of the same name. None of them is specific to this game: they are
// candidates for the framework.
#include "rt.h"
#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CRT(set, name) void I_api_ms_win_crt_##set##_l1_1_0_dll_##name(CPU *c)
#define CP(name) void I_msvcp140_dll_##name(CPU *c)
enum { CRT_EINVAL = 22, CRT_ERANGE = 34 };

// ---------------- C runtime ----------------

CRT(heap, _malloc_base);
CRT(heap, malloc);
CRT(heap, free);
CRT(heap, _malloc_base) {
    I_api_ms_win_crt_heap_l1_1_0_dll_malloc(c);
}
CRT(heap, _free_base) {
    I_api_ms_win_crt_heap_l1_1_0_dll_free(c);
}
CRT(convert, _itoa_s) {   // (value, buffer, size, radix)
    int32_t value = (int32_t)A0;
    char *out = PTR(A1);
    size_t size = A2;
    uint32_t radix = (uint32_t)A3;
    if (!out || !size || radix < 2 || radix > 36) {
        RET(CRT_EINVAL);
        return;
    }
    char digits[40];
    int count = 0;
    int negative = value < 0 && radix == 10;
    uint32_t rest = negative ? 0u - (uint32_t)value : (uint32_t)value;
    do {
        digits[count++] = "0123456789abcdefghijklmnopqrstuvwxyz"[rest % radix];
        rest /= radix;
    } while (rest);
    if (negative)
        digits[count++] = '-';
    if ((size_t)count + 1 > size) {
        out[0] = 0;
        RET(CRT_ERANGE);
        return;
    }
    for (int i = 0; i < count; i++)
        out[i] = digits[count - 1 - i];
    out[count] = 0;
    RET(0);
}
CRT(environment, getenv_s) {   // (size_t *needed, buffer, size, name)
    const char *value = A3 ? rt_guest_env(PTR(A3)) : NULL;
    size_t needed = value ? strlen(value) + 1 : 0;
    if (A0)
        wr64(A0, needed);
    if (A1 && A2)
        *(char *)PTR(A1) = 0;
    if (value && A1 && needed <= A2)
        memcpy(PTR(A1), value, needed);
    RET(value && A1 && needed > A2 ? CRT_ERANGE : 0);
}
CRT(locale, _setmbcp) {
    RET(0);
}
CRT(math, _fdtest) {   // (float *): FP_NAN 2, FP_INFINITE 1, FP_ZERO 0, FP_NORMAL -1, FP_SUBNORMAL -2
    uint32_t bits = rd32(A0);
    uint32_t exponent = (bits >> 23) & 0xFF;
    uint32_t mantissa = bits & 0x7FFFFF;
    int result = exponent == 0xFF ? (mantissa ? 2 : 1) : exponent ? -1 : mantissa ? -2 : 0;
    RET((uint32_t)(int16_t)result & 0xFFFF);
}
// __p___argc / __p___argv: the command line, split the way the C runtime splits it
void I_kernel32_dll_GetCommandLineA(CPU *c);
static int32_t guest_argc;
static uint64_t guest_argv;
static CPU *argument_cpu;
static void split_command_line(void) {
    I_kernel32_dll_GetCommandLineA(argument_cpu);
    const char *cursor = PTR(argument_cpu->rax);
    size_t length = strlen(cursor);
    char *text = malloc(length + 1);
    uint64_t *arguments = calloc(length + 2, sizeof *arguments);
    while (*cursor) {
        while (*cursor == ' ' || *cursor == '\t')
            cursor++;
        if (!*cursor)
            break;
        arguments[guest_argc++] = G(text);
        for (int quoted = 0; *cursor && (quoted || (*cursor != ' ' && *cursor != '\t')); cursor++) {
            if (*cursor == '"')
                quoted = !quoted;
            else
                *text++ = *cursor;
        }
        *text++ = 0;
        text = strcpy(malloc(length + 1), "");
    }
    guest_argv = G(arguments);
}
static void arguments_ready(CPU *c) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    argument_cpu = c;
    pthread_once(&once, split_command_line);
}
CRT(runtime, __p___argc) {
    arguments_ready(c);
    RET(G(&guest_argc));
}
CRT(runtime, __p___argv) {
    arguments_ready(c);
    RET(G(&guest_argv));
}
static uint32_t change_case(uint64_t text, uint64_t size, int (*change)(int)) {
    char *cursor = PTR(text);
    if (!cursor || strnlen(cursor, size) >= size)
        return CRT_EINVAL;
    for (; *cursor; cursor++)
        *cursor = (char)change((unsigned char)*cursor);
    return 0;
}
static int ascii_lower(int ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
}
static int ascii_upper(int ch) {
    return ch >= 'a' && ch <= 'z' ? ch - 32 : ch;
}
CRT(string, _strlwr_s) {
    RET(change_case(A0, A1, ascii_lower));
}
CRT(string, _strupr_s) {
    RET(change_case(A0, A1, ascii_upper));
}
CRT(string, strcoll) {   // the "C" locale: plain comparison
    int order = strcmp(PTR(A0), PTR(A1));
    RET((uint32_t)((order > 0) - (order < 0)));
}
static int compare_wide(const uint16_t *a, const uint16_t *b, int (*change)(int)) {
    for (;; a++, b++) {
        int left = change && *a < 128 ? change(*a) : *a;
        int right = change && *b < 128 ? change(*b) : *b;
        if (left != right)
            return left < right ? -1 : 1;
        if (!left)
            return 0;
    }
}
CRT(string, wcscoll) {
    RET((uint32_t)compare_wide(PTR(A0), PTR(A1), NULL));
}
CRT(string, _wcsicoll) {
    RET((uint32_t)compare_wide(PTR(A0), PTR(A1), ascii_lower));
}
void I_kernel32_dll_InitializeCriticalSectionEx(CPU *c);
void I_vcruntime140_dll___vcrt_InitializeCriticalSectionEx(CPU *c) {
    I_kernel32_dll_InitializeCriticalSectionEx(c);
}

// ---------------- kernel32, shlwapi, advapi32, winmm ----------------

void I_kernel32_dll_ExpandEnvironmentStringsA(CPU *c) {   // (source, destination, size) -> characters with the NUL
    const char *source = PTR(A0);
    char *out = PTR(A1);
    uint32_t size = (uint32_t)A2;
    uint32_t length = 0;
#define PUT(ch) do { if (out && length < size) out[length] = (ch); length++; } while (0)
    while (*source) {
        const char *end = *source == '%' ? strchr(source + 1, '%') : NULL;
        if (end) {
            char name[256];
            snprintf(name, sizeof name, "%.*s", (int)(end - source - 1), source + 1);
            const char *value = rt_guest_env(name);
            if (value) {
                for (; *value; value++)
                    PUT(*value);
                source = end + 1;
                continue;
            }
        }
        PUT(*source);
        source++;
    }
    PUT(0);
#undef PUT
    RET(length);
}
void I_kernel32_dll_SetThreadExecutionState(CPU *c) {
    RET(0x80000000u);   // ES_CONTINUOUS, the previous state
}
void I_kernel32_dll_FileTimeToSystemTime(CPU *c);
void I_kernel32_dll_SystemTimeToFileTime(CPU *c);
void I_kernel32_dll_TzSpecificLocalTimeToSystemTime(CPU *c) {   // (zone, local, universal): in this Mac's time zone
    uint64_t local = A1;
    uint64_t universal = A2;
    struct tm when = { .tm_year = rd16(local) - 1900, .tm_mon = rd16(local + 2) - 1, .tm_mday = rd16(local + 6),
                       .tm_hour = rd16(local + 8), .tm_min = rd16(local + 10), .tm_sec = rd16(local + 12),
                       .tm_isdst = -1 };
    uint16_t milliseconds = rd16(local + 14);
    time_t seconds = mktime(&when);
    gmtime_r(&seconds, &when);
    wr16(universal, (uint16_t)(when.tm_year + 1900));
    wr16(universal + 2, (uint16_t)(when.tm_mon + 1));
    wr16(universal + 4, (uint16_t)when.tm_wday);
    wr16(universal + 6, (uint16_t)when.tm_mday);
    wr16(universal + 8, (uint16_t)when.tm_hour);
    wr16(universal + 10, (uint16_t)when.tm_min);
    wr16(universal + 12, (uint16_t)when.tm_sec);
    wr16(universal + 14, milliseconds);
    RET(1);
}
void I_kernel32_dll_Process32First(CPU *c) {   // no processes to list
    set_last_error(18 /* ERROR_NO_MORE_FILES */);
    RET(0);
}
void I_kernel32_dll_Process32Next(CPU *c) {
    set_last_error(18 /* ERROR_NO_MORE_FILES */);
    RET(0);
}
void I_shlwapi_dll_PathFileExistsW(CPU *c) {
    char *path = A0 ? w16_to_utf8(PTR(A0)) : NULL;
    char *host = path ? rt_host_path(path) : NULL;
    RET(host && access(host, F_OK) == 0);
    free(host);
    free(path);
}
void I_shlwapi_dll_PathRemoveFileSpecW(CPU *c) {
    uint16_t *path = PTR(A0);
    uint16_t *cut = NULL;
    for (uint16_t *cursor = path; path && *cursor; cursor++)
        if (*cursor == '\\')
            cut = cursor;
    if (cut && (cut == path || cut[-1] == ':'))
        cut++;   // the root keeps its backslash
    int removed = cut && *cut;
    if (cut)
        *cut = 0;
    RET(removed);
}
void I_advapi32_dll_CryptAcquireContextA(CPU *c) {   // a provider for random numbers only
    if (A0)
        wr64(A0, 1);
    RET(1);
}
void I_advapi32_dll_CryptReleaseContext(CPU *c) {
    RET(1);
}
void I_advapi32_dll_CryptGenRandom(CPU *c) {
    arc4random_buf(PTR(A2), (uint32_t)A1);
    RET(1);
}
// WTS: no sessions to list
void I_wtsapi32_dll_WTSEnumerateSessionsA(CPU *c) {   // (server, reserved, version, **sessions, *count)
    if (A3)
        wr64(A3, 0);
    if (AN(4))
        wr32(AN(4), 0);
    RET(0);
}
void I_wtsapi32_dll_WTSFreeMemory(CPU *c) {
}
void I_wtsapi32_dll_WTSQuerySessionInformationA(CPU *c) {
    RET(0);
}
void I_user32_dll_GetMenu(CPU *c) {   // no window has a menu
    RET(0);
}

// ---------------- msvcp140 ----------------
// The object layouts are the ones framework/win64/runtime/msvcp.c describes.
enum { IOS_STATE = 0x10, IOS_BUFFER = 0x48, EOFBIT = 1, FAILBIT = 2, BADBIT = 4 };
enum { V_XSGETN = 8, V_SEEKPOS = 11, MODE_OUT = 2, FPOS_SIZE = 24 };
CP(__Getgloballocale_locale_std__CAPEAV_Locimp_12_XZ);
CP(__Ipfx___basic_istream_DU__char_traits_D_std___std__QEAA_N_N_Z);
CP(_setstate___basic_ios_DU__char_traits_D_std___std__QEAAXH_N_Z);

static uint64_t ios_of(uint64_t stream) {   // through the virtual base table
    return stream + (uint64_t)(int64_t)(int32_t)rd32(rd64(stream) + 4);
}
static void add_state(CPU *c, uint64_t ios, uint32_t bits) {
    c->rcx = ios;
    c->rdx = bits;
    c->r8 = 0;
    I_msvcp140_dll__setstate___basic_ios_DU__char_traits_D_std___std__QEAAXH_N_Z(c);
}
CP(_read___basic_istream_DU__char_traits_D_std___std__QEAAAEAV12_PEAD_J_Z) {   // read(destination, count)
    uint64_t stream = A0;
    uint64_t destination = A1;
    uint64_t count = A2;
    uint64_t ios = ios_of(stream);
    uint64_t got = 0;
    c->rdx = 1;   // unformatted: whitespace is kept
    I_msvcp140_dll___Ipfx___basic_istream_DU__char_traits_D_std___std__QEAA_N_N_Z(c);
    if ((c->rax & 0xFF) && (int64_t)count > 0) {
        uint64_t buffer = rd64(ios + IOS_BUFFER);
        uint64_t arguments[3] = { buffer, destination, count };
        got = guest_call(c, rd64(rd64(buffer) + 8 * V_XSGETN), 3, arguments);
        if (got != count)
            add_state(c, ios, EOFBIT | FAILBIT);
    }
    wr64(stream + 8, got);   // _Chcount
    RET(stream);
}
CP(_seekp___basic_ostream_DU__char_traits_D_std___std__QEAAAEAV12_V__fpos_U_Mbstatet___2__Z) {   // seekp(position)
    uint64_t stream = A0;
    uint64_t ios = ios_of(stream);
    uint8_t position[FPOS_SIZE];
    uint8_t result[FPOS_SIZE];
    memcpy(position, PTR(A1), sizeof position);
    if (!(rd32(ios + IOS_STATE) & (FAILBIT | BADBIT))) {
        uint64_t buffer = rd64(ios + IOS_BUFFER);
        uint64_t arguments[4] = { buffer, G(result), G(position), MODE_OUT };
        guest_call(c, rd64(rd64(buffer) + 8 * V_SEEKPOS), 4, arguments);
        if (rd64(G(result)) + rd64(G(result) + 8) == (uint64_t)-1)
            add_state(c, ios, FAILBIT);
    }
    RET(stream);
}
// A locale is { padding, _Locimp * }; there is only the "C" locale.
static uint64_t c_locale_object[2];
static uint64_t c_locale_imp(CPU *c) {
    I_msvcp140_dll___Getgloballocale_locale_std__CAPEAV_Locimp_12_XZ(c);
    return c->rax;
}
CP(__Init_locale_std__CAPEAV_Locimp_12__N_Z) {
    RET(c_locale_imp(c));
}
CP(_classic_locale_std__SAAEBV12_XZ) {
    c_locale_object[1] = c_locale_imp(c);
    RET(G(c_locale_object));
}
CP(_global_locale_std__SA_AV12_AEBV12__Z) {   // global(new) -> the previous one, through the hidden pointer
    uint64_t result = A0;
    uint64_t imp = c_locale_imp(c);
    wr64(result, 0);
    wr64(result + 8, imp);
    RET(result);
}

// Data the exe imports from msvcp140 that rt_data_import doesn't know: the slots are filled in before the game's
// first instruction (patches.txt calls this at the entry point).
void detroit_bind_data_imports(void) {
    static const int64_t bad_offset = -1;
    static uint64_t time_get_id;
    for (int i = 0; i < ngimports; i++) {
        if (!strcmp(gimports[i].name, "msvcp140.dll!?_BADOFF@std@@3_JB"))
            wr64(gimports[i].slot, G(&bad_offset));
        else if (strstr(gimports[i].name, "msvcp140.dll!?id@?$time_get@D"))
            wr64(gimports[i].slot, G(&time_get_id));
    }
}

// ---------------- xaudio2_8, more of the C runtime ----------------
void I_xaudio2_9_dll_XAudio2Create(CPU *c);
void I_xaudio2_8_dll_XAudio2Create(CPU *c) {   // Bink's audio output asks for 2.8, whose interface is 2.9's
    I_xaudio2_9_dll_XAudio2Create(c);
}
void I_api_ms_win_crt_heap_l1_1_0_dll__msize(CPU *c);
void I_api_ms_win_crt_heap_l1_1_0_dll_realloc(CPU *c);
CRT(heap, _recalloc) {   // (block, count, size): realloc, with the new part zeroed
    uint64_t block = A0;
    uint64_t bytes = A1 * A2;
    uint64_t old_size = 0;
    if (block) {
        I_api_ms_win_crt_heap_l1_1_0_dll__msize(c);
        old_size = c->rax;
    }
    c->rcx = block;
    c->rdx = bytes;
    I_api_ms_win_crt_heap_l1_1_0_dll_realloc(c);
    if (c->rax && bytes > old_size)
        memset(PTR(c->rax + old_size), 0, bytes - old_size);
}

// Sleep, through src/overrides.h. While its renderer starts, the game's first thread waits in `while (!ready) Sleep(0)`.
// The renderer's thread makes the Vulkan surface meanwhile, which needs the Mac's main thread, so that thread takes
// care of the window while it sleeps.
#include "host/time.h"
#include "cocoa.h"
#include <sys/event.h>
#include <unistd.h>
void I_kernel32_dll_Sleep(CPU *c);
// The game's frame limiter sleeps for what is left of a frame. macOS lengthens ordinary sleeps by up to 10 ms to save
// power (25 fps instead of 30, 50 instead of 60); a timer marked critical is on time.
static int sleep_on_time(uint32_t ms) {
    int queue = kqueue();
    if (queue < 0)
        return 0;
    struct kevent64_s timer, fired;
    EV_SET64(&timer, 1, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_CRITICAL | NOTE_USECONDS, ms * 1000ll, 0, 0, 0);
    uint64_t end = host_uptime_ns() + ms * 1000000ull;
    int ok = kevent64(queue, &timer, 1, &fired, 1, 0, NULL) == 1 && !(fired.flags & EV_ERROR);
    close(queue);
    return ok && host_uptime_ns() + 500000 >= end;
}
void D_kernel32_dll_Sleep(CPU *c) {
    static uint64_t next_pump;   // only the main thread uses it
    if (!pthread_main_np()) {
        uint32_t wait = (uint32_t)A0;
        if (!wait || wait > 100 || !sleep_on_time(wait))
            I_kernel32_dll_Sleep(c);
        return;
    }
    uint32_t ms = (uint32_t)A0;
    uint64_t now = host_uptime_ns();
    if (ms && ms < 1000) {
        uint64_t end = now + ms * 1000000ull;
        while ((now = host_uptime_ns()) < end)
            cocoa_pump((int)((end - now + 999999) / 1000000));
        return;
    }
    if (now >= next_pump) {
        cocoa_pump(0);
        next_pump = host_uptime_ns() + 4000000;
    }
    I_kernel32_dll_Sleep(c);
}
