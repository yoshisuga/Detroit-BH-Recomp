// Detroit packs critical sections and condition variables into structures at odd offsets (0x263, 0x28b...). On x86 an
// atomic operation works at any address; on arm64 it faults when it crosses 16 bytes. A lock whose address is not a
// multiple of 8 is therefore kept in an aligned object of its own, found by the lock's address. The other locks go
// straight to the runtime.
#include "rt.h"
#include <pthread.h>

typedef struct Shadow {
    struct Shadow *next;
    uint64_t address;                                  // the lock in the game's structure
    uint64_t object[8] __attribute__((aligned(16)));   // CRITICAL_SECTION (0x28), or an SRWLOCK / CONDITION_VARIABLE
} Shadow;
enum { BUCKETS = 4096 };
static Shadow *_Atomic buckets[BUCKETS];
static pthread_mutex_t insert_lock = PTHREAD_MUTEX_INITIALIZER;

static Shadow *find(Shadow *shadow, uint64_t address) {
    while (shadow && shadow->address != address)
        shadow = shadow->next;
    return shadow;
}
// Shadows are never freed: a structure made later at the same address initializes its lock again.
static uint64_t aligned(uint64_t address) {
    if (!(address & 7))
        return address;
    Shadow *_Atomic *bucket = &buckets[(address ^ (address >> 12)) % BUCKETS];
    Shadow *shadow = find(*bucket, address);
    if (!shadow) {
        pthread_mutex_lock(&insert_lock);
        shadow = find(*bucket, address);
        if (!shadow) {
            shadow = aligned_alloc(16, sizeof *shadow);
            *shadow = (Shadow){ .next = *bucket, .address = address };
            *bucket = shadow;
        }
        pthread_mutex_unlock(&insert_lock);
    }
    return G(shadow->object);
}

#define FORWARD(name) \
    void I_kernel32_dll_##name(CPU *c); \
    void D_kernel32_dll_##name(CPU *c) { \
        c->rcx = aligned(c->rcx); \
        I_kernel32_dll_##name(c); \
    }
#define FORWARD_TWO(name) \
    void I_kernel32_dll_##name(CPU *c); \
    void D_kernel32_dll_##name(CPU *c) { \
        c->rcx = aligned(c->rcx); \
        c->rdx = aligned(c->rdx); \
        I_kernel32_dll_##name(c); \
    }
FORWARD(InitializeCriticalSection)
FORWARD(InitializeCriticalSectionAndSpinCount)
FORWARD(InitializeCriticalSectionEx)
FORWARD(EnterCriticalSection)
FORWARD(TryEnterCriticalSection)
FORWARD(LeaveCriticalSection)
FORWARD(DeleteCriticalSection)
FORWARD(InitializeConditionVariable)
FORWARD(WakeConditionVariable)
FORWARD(WakeAllConditionVariable)
FORWARD(InitializeSRWLock)
FORWARD(AcquireSRWLockExclusive)
FORWARD(AcquireSRWLockShared)
FORWARD(ReleaseSRWLockExclusive)
FORWARD(ReleaseSRWLockShared)
FORWARD(TryAcquireSRWLockExclusive)
FORWARD(TryAcquireSRWLockShared)
FORWARD_TWO(SleepConditionVariableCS)
FORWARD_TWO(SleepConditionVariableSRW)
