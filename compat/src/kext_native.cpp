// kext package: the system calls behind compat/src/kext_*.cpp. Compiled WITHOUT the game prefix
// (listed as "plain" in build/kext.sources): plain macOS headers, real `long`. Interface: kext_native.h.
#include "kext_native.h"

#include <dispatch/dispatch.h>
#include <errno.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <unistd.h>
#include <uuid/uuid.h>

int ff_kx_host_uuid(char out[37]) {
    uuid_t u;
    struct timespec wait = {1, 0};
    if (gethostuuid(u, &wait) != 0) return errno ? errno : -1;
    uuid_unparse_upper(u, out);
    return 0;
}

static void volumeName(const char* mount, char* out, size_t n) {
    struct attrlist al = {};
    al.bitmapcount = ATTR_BIT_MAP_COUNT;
    al.commonattr = ATTR_CMN_NAME;
    struct {
        uint32_t len;
        attrreference_t ref;
        char buf[1024];
    } __attribute__((packed)) ab;
    out[0] = 0;
    if (getattrlist(mount, &al, &ab, sizeof ab, 0) == 0) strlcpy(out, (const char*)&ab.ref + ab.ref.attr_dataoffset, n);
}

int ff_kx_volume_info(const char* path, struct ff_kx_volume* out) {
    struct statfs s;
    if (statfs(path && *path ? path : ".", &s) != 0) return errno;
    memset(out, 0, sizeof *out);
    strlcpy(out->mount, s.f_mntonname, sizeof out->mount);
    strlcpy(out->fstype, s.f_fstypename, sizeof out->fstype);
    out->bsize = s.f_bsize;
    out->total = (uint64_t)s.f_blocks * s.f_bsize;
    out->avail = (uint64_t)s.f_bavail * s.f_bsize;
    out->free = (uint64_t)s.f_bfree * s.f_bsize;
    out->boot = strcmp(s.f_mntonname, "/") == 0 || strcmp(s.f_mntonname, "/System/Volumes/Data") == 0;
    volumeName(out->boot ? "/" : s.f_mntonname, out->name, sizeof out->name);
    return 0;
}

int ff_kx_region(uint64_t addr, uint64_t* base, uint64_t* size, int* prot, int* maxprot, int* shared) {
    mach_vm_address_t a = addr;
    mach_vm_size_t sz = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t obj = MACH_PORT_NULL;
    kern_return_t kr = mach_vm_region(mach_task_self(), &a, &sz, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &obj);
    if (kr == KERN_INVALID_ADDRESS) return 1;
    if (kr != KERN_SUCCESS) return -1;
    *base = a;
    *size = sz;
    *prot = info.protection;
    *maxprot = info.max_protection;
    *shared = info.shared;
    return 0;
}

int ff_kx_protect(uint64_t addr, uint64_t size, int prot) {
    return mprotect((void*)(uintptr_t)addr, (size_t)size, prot) == 0 ? 0 : errno;
}

uint64_t ff_kx_page_size() { return (uint64_t)getpagesize(); }

int ff_kx_task_memory(uint64_t* resident, uint64_t* residentPeak, uint64_t* footprint, uint64_t* footprintPeak, uint32_t* faults) {
    task_vm_info_data_t vm;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &count) != KERN_SUCCESS) return -1;
    *resident = vm.resident_size;
    *residentPeak = vm.resident_size_peak;
    *footprint = vm.phys_footprint;
    *footprintPeak = count >= TASK_VM_INFO_REV2_COUNT ? vm.ledger_phys_footprint_peak : vm.phys_footprint;
    task_events_info_data_t ev;
    count = TASK_EVENTS_INFO_COUNT;
    *faults = task_info(mach_task_self(), TASK_EVENTS_INFO, (task_info_t)&ev, &count) == KERN_SUCCESS ? (uint32_t)ev.faults : 0;
    return 0;
}

void* ff_kx_map(int fd, uint64_t offset, uint64_t size, int prot, int priv) {
    void* p = mmap(NULL, (size_t)size, prot, priv ? MAP_PRIVATE : MAP_SHARED, fd, (off_t)offset);
    return p == MAP_FAILED ? NULL : p;
}
int ff_kx_unmap(void* p, uint64_t size) { return munmap(p, (size_t)size) == 0 ? 0 : errno; }
int ff_kx_sync(void* p, uint64_t size) { return msync(p, (size_t)size, MS_SYNC) == 0 ? 0 : errno; }

void ff_kx_async(void (*fn)(void*), void* ctx) {
    dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ctx, fn);
}

void* ff_kx_timer_new(void (*fire)(void*), void (*cancelled)(void*), void* ctx) {
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0));
    if (!s) return NULL;
    dispatch_set_context(s, ctx);
    dispatch_source_set_event_handler_f(s, fire);
    dispatch_source_set_cancel_handler_f(s, cancelled);
    dispatch_source_set_timer(s, DISPATCH_TIME_FOREVER, DISPATCH_TIME_FOREVER, 0);
    dispatch_resume(s);
    return (void*)s;
}
void ff_kx_timer_set(void* t, int64_t delay_ns, uint64_t period_ns, uint64_t leeway_ns) {
    dispatch_source_t s = (dispatch_source_t)t;
    if (delay_ns < 0) dispatch_source_set_timer(s, DISPATCH_TIME_FOREVER, DISPATCH_TIME_FOREVER, 0);
    else dispatch_source_set_timer(s, dispatch_time(DISPATCH_TIME_NOW, delay_ns), period_ns ? period_ns : DISPATCH_TIME_FOREVER, leeway_ns);
}
void ff_kx_timer_close(void* t) {
    dispatch_source_t s = (dispatch_source_t)t;
    dispatch_source_cancel(s);
    dispatch_release(s);
}
