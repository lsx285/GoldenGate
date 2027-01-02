#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <stdio.h>

static void dump(const char *what, kern_return_t err, const uint8_t *b, size_t n)
{
    printf("%s: %x size %zu:", what, err, n);
    for (size_t i = 0; i < n && i < 256; i++) printf("%s%02x", i % 8 ? "" : " ", b[i]);
    printf("\n");
}

int main(int argc, char **argv)
{
    void *apfs = dlopen("/System/Library/PrivateFrameworks/APFS.framework/APFS", RTLD_NOW);
    int (*extended)(const char *, CFTypeRef *) = dlsym(apfs, "APFSExtendedSpaceInfo");
    int (*container)(const char *, uint64_t *, uint64_t *) = dlsym(apfs, "APFSContainerGetSpaceInfo");
    int (*volume)(const char *, uint64_t *, uint64_t *) = dlsym(apfs, "APFSVolumeGetSpaceInfo");
    int (*list)(const char *, CFTypeRef *) = dlsym(apfs, "APFSVolumeListUUIDsOfUnlockRecords");
    int (*record)(const char *, const uint8_t *, CFTypeRef *) = dlsym(apfs, "APFSVolumeGetUnlockRecord");
    for (int i = 1; i < argc; i++) {
        CFTypeRef info = nullptr, records = nullptr, data = nullptr;
        uint64_t a = 0, b = 0, c = 0, d = 0;
        static const uint8_t none[16] = {1};
        int e = extended(argv[i], &info), l = list(argv[i], &records), r = record(argv[i], none, &data);
        printf("%s extended %x list %x missing record %x\n", argv[i], e, l, r);
        fflush(stdout);
        if (info) CFShow(info);
        if (records) printf("%ld records\n", CFArrayGetCount(records));
        e = container(argv[i], &a, &b), l = volume(argv[i], &c, &d);
        printf("container %x %llu %llu volume %x %llu %llu\n", e, a, b, l, c, d);
    }
    io_iterator_t it;
    IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("AppleAPFSContainer"), &it);
    for (io_service_t s; (s = IOIteratorNext(it)); IOObjectRelease(s)) {
        io_connect_t port = 0;
        kern_return_t err = IOServiceOpen(s, mach_task_self(), 0, &port);
        printf("container open %x\n", err);
        if (err) continue;
        uint8_t b[0x4c8] = {};
        size_t n = sizeof b;
        err = IOConnectCallStructMethod(port, 6, nullptr, 0, b, &n);
        dump("method 6", err, b, n);
        for (uint32_t index = 0; index < 6; index++) {
            n = 16;
            err = IOConnectCallStructMethod(port, 7, &index, 4, b, &n);
            dump("method 7", err, b, n);
            n = 8;
            err = IOConnectCallStructMethod(port, 0x37, &index, 4, b, &n);
            dump("method 37", err, b, n);
        }
        IOServiceClose(port);
    }
}
