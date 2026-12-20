// Interface between the kext files compiled with the game prefix (compat/src/kext_*.cpp) and
// kext_native.cpp, which is compiled WITHOUT the prefix because it needs system headers that are not on
// ff_prefix.h's list (mach, sys/mman.h, sys/mount.h, sys/attr.h, dispatch). Fixed-width types only.
#pragma once
#include <stddef.h>
#include <stdint.h>

extern "C" {
// gethostuuid() - the same value as IOKit's IOPlatformUUID - as upper-case text. 0 on success.
int ff_kx_host_uuid(char out[37]);

struct ff_kx_volume {
    char mount[1024];  // mount point of the volume holding the path
    char name[256];    // volume name; for the boot volume (and its Data volume) the name of "/"
    char fstype[16];   // "apfs", "msdos", ...
    uint64_t total, avail, free;  // bytes; avail = available to the caller
    uint32_t bsize;    // fundamental block size
    int boot;          // 1 if the path is on the boot volume ("/" or "/System/Volumes/Data")
};
int ff_kx_volume_info(const char* path, struct ff_kx_volume* out); // 0 or errno

// Virtual memory of the own task. prot/maxprot bits: 1 read, 2 write, 4 execute (VM_PROT_*).
int ff_kx_region(uint64_t addr, uint64_t* base, uint64_t* size, int* prot, int* maxprot, int* shared); // 0 ok, 1 nothing at/after addr
int ff_kx_protect(uint64_t addr, uint64_t size, int prot); // mprotect: 0 or errno
uint64_t ff_kx_page_size();
int ff_kx_task_memory(uint64_t* resident, uint64_t* residentPeak, uint64_t* footprint, uint64_t* footprintPeak,
                      uint32_t* faults); // 0 ok
void* ff_kx_map(int fd, uint64_t offset, uint64_t size, int prot, int priv); // NULL (errno set) on failure
int ff_kx_unmap(void* p, uint64_t size);
int ff_kx_sync(void* p, uint64_t size);

// Grand Central Dispatch: work on the global concurrent queue, and timers whose handler never runs
// concurrently with itself. `cancelled(ctx)` runs once after the last handler, following ff_kx_timer_close.
void ff_kx_async(void (*fn)(void*), void* ctx);
void* ff_kx_timer_new(void (*fire)(void*), void (*cancelled)(void*), void* ctx);
void ff_kx_timer_set(void* t, int64_t delay_ns, uint64_t period_ns, uint64_t leeway_ns); // delay < 0: disarm; period 0: once
void ff_kx_timer_close(void* t);
}
