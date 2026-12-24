// The Metal libraries of the game's shaders, kept in a file (Objective-C, see the Makefile). Metal has a cache of its
// own for libraries compiled from source, but it drops the oldest ones at about 1 GB, and this game's are more: on a
// phone, compiling one again takes about half a second. The machine code made from a library stays in Metal's other
// cache, and a library that comes from here finds it there.
// The file: one record after the other, each a header and the library, compressed. Only for the system version that
// made it. On iOS; on the Mac with DETROIT_LIBRARY_CACHE=1.
#import <Metal/Metal.h>
#include "game.h"
#include "library_cache.h"
#include "rt.h"
#include <CommonCrypto/CommonDigest.h>
#include <compression.h>
#include <fcntl.h>
#include <os/lock.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

#define MAGIC 0x4c424944u   // "DIBL"
typedef struct { uint32_t magic, raw_size, size, check; uint8_t key[CC_SHA256_DIGEST_LENGTH]; } Record;
typedef struct { uint64_t offset; uint32_t raw_size, size, check; } Place;
static NSMutableDictionary<NSData *, NSValue *> *places;
static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static uint64_t file_size;
static int file = -1;

@interface NSObject (MetalLibraryContents)
- (NSData *)libraryDataContents;   // of a library: the same as a .metallib file
@end

static uint32_t check_of(const uint8_t *data, size_t size) {   // FNV-1a
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < size; i++)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static void open_file(void) {
    char system[64] = "";
    size_t length = sizeof system;
    sysctlbyname("kern.osversion", system, &length, NULL, 0);
    NSString *folder = [NSString stringWithFormat:@"%s/Library/Caches/%s", getenv("HOME") ?: "", rt_game.data_name];
    NSString *name = [NSString stringWithFormat:@"metal-libraries-%s.bin", system];
    NSFileManager *files = NSFileManager.defaultManager;
    [files createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:NULL];
    for (NSString *old in [files contentsOfDirectoryAtPath:folder error:NULL])   // another system version's
        if ([old hasPrefix:@"metal-libraries-"] && ![old isEqual:name])
            [files removeItemAtPath:[folder stringByAppendingPathComponent:old] error:NULL];
    places = [NSMutableDictionary dictionary];
    int fd = open([folder stringByAppendingPathComponent:name].fileSystemRepresentation, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    struct stat info;
    if (fd < 0 || fstat(fd, &info))
        return;
    uint64_t at = 0;
    Record r;
    while (pread(fd, &r, sizeof r, (off_t)at) == sizeof r && r.magic == MAGIC &&
           at + sizeof r + r.size <= (uint64_t)info.st_size) {
        Place place = { at + sizeof r, r.raw_size, r.size, r.check };
        places[[NSData dataWithBytes:r.key length:sizeof r.key]] = [NSValue valueWithBytes:&place objCType:@encode(Place)];
        at += sizeof r + r.size;
    }
    if (at < (uint64_t)info.st_size)   // the app was ended while it wrote
        ftruncate(fd, (off_t)at);
    file_size = at;
    file = fd;
    rt_log("[shaders] %lu Metal libraries kept, %.0f MB\n", (unsigned long)places.count, at / 1e6);
}

static NSData *key_of(MTL4LibraryDescriptor *descriptor) {
    NSString *options = [NSString stringWithFormat:@"%lu %ld %ld\n", (unsigned long)descriptor.options.languageVersion,
                                  (long)descriptor.options.mathMode, (long)descriptor.options.mathFloatingPointFunctions];
    const char *source = descriptor.source.UTF8String;
    CC_SHA256_CTX sha;
    CC_SHA256_Init(&sha);
    CC_SHA256_Update(&sha, options.UTF8String, (CC_LONG)strlen(options.UTF8String));
    CC_SHA256_Update(&sha, source, (CC_LONG)strlen(source));
    NSMutableData *key = [NSMutableData dataWithLength:CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(key.mutableBytes, &sha);
    return key;
}
static id<MTLLibrary> kept_library(id<MTLDevice> device, NSData *key) {
    Place place;
    os_unfair_lock_lock(&lock);
    NSValue *value = places[key];
    os_unfair_lock_unlock(&lock);
    if (!value)
        return nil;
    [value getValue:&place size:sizeof place];
    uint8_t *packed = malloc(place.size), *raw = malloc(place.raw_size);
    id<MTLLibrary> library = nil;
    if (packed && raw && pread(file, packed, place.size, (off_t)place.offset) == place.size &&
        check_of(packed, place.size) == place.check &&
        compression_decode_buffer(raw, place.raw_size, packed, place.size, NULL, COMPRESSION_LZFSE) == place.raw_size) {
        dispatch_data_t data = dispatch_data_create(raw, place.raw_size, NULL, DISPATCH_DATA_DESTRUCTOR_FREE);
        raw = NULL;
        library = [device newLibraryWithData:data error:NULL];
    }
    free(packed);
    free(raw);
    return library;
}
static void keep_library(id<MTLLibrary> library, NSData *key) {
    if (![(id)library respondsToSelector:@selector(libraryDataContents)])
        return;
    NSData *raw = [(id)library libraryDataContents];
    if (raw.length < 4 || raw.length > 64 << 20 || memcmp(raw.bytes, "MTLB", 4))
        return;
    uint8_t *record = malloc(sizeof(Record) + raw.length);
    size_t size = record ? compression_encode_buffer(record + sizeof(Record), raw.length, raw.bytes, raw.length, NULL,
                                                     COMPRESSION_LZFSE) : 0;
    if (size) {
        Record r = { MAGIC, (uint32_t)raw.length, (uint32_t)size, check_of(record + sizeof r, size), { 0 } };
        memcpy(r.key, key.bytes, sizeof r.key);
        memcpy(record, &r, sizeof r);
        os_unfair_lock_lock(&lock);
        Place place = { file_size + sizeof r, r.raw_size, r.size, r.check };
        // (one that turned out damaged is written again: the later record counts)
        if (pwrite(file, record, sizeof r + size, (off_t)file_size) == (ssize_t)(sizeof r + size)) {
            file_size += sizeof r + size;
            places[key] = [NSValue valueWithBytes:&place objCType:@encode(Place)];
        }
        os_unfair_lock_unlock(&lock);
    }
    free(record);
}

int detroit_library_cache_wanted(void) {
    const char *setting = getenv("DETROIT_LIBRARY_CACHE");
#ifdef HOST_IOS
    return !setting || atoi(setting);
#else
    return setting && atoi(setting);
#endif
}
id detroit_library(id compiler, id descriptor, id (^compile)(void)) {
    static dispatch_once_t once;
    if (!detroit_library_cache_wanted())
        return compile();
    dispatch_once(&once, ^{ open_file(); });
    MTL4LibraryDescriptor *wanted = descriptor;
    if (file < 0 || !wanted.source || wanted.options.preprocessorMacros.count)
        return compile();
    NSData *key;
    id<MTLLibrary> library;
    @autoreleasepool {
        key = key_of(wanted);
        library = kept_library([(id<MTL4Compiler>)compiler device], key);
    }
    if (library || !(library = compile()))   // (outside the pool: its error is the caller's)
        return library;
    @autoreleasepool {
        keep_library(library, key);
    }
    return library;
}
