#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <stdio.h>

typedef struct {
    void *at;
    uint64_t size;
} Data;

static void dump(const char *what, int err, const void *b, size_t n)
{
    printf("%s: %x size %zu:", what, err, n);
    for (size_t i = 0; !err && i < n && i < 512; i++) printf("%s%02x", i % 8 ? "" : " ", ((const uint8_t *)b)[i]);
    printf("\n");
    fflush(stdout);
}

static size_t octets(uint8_t *to, const void *from, size_t n)
{
    size_t head = n < 128 ? 2 : 4;
    to[0] = 4;
    if (n < 128) to[1] = n;
    else to[1] = 0x82, to[2] = n >> 8, to[3] = n;
    if (n) memcpy(to + head, from, n);
    return head + n;
}

static void state(io_connect_t port, const char *what, Data blob)
{
    uint8_t in[2048] = {0x30, 0x82}, out[4096];
    uint64_t params[3] = {};
    size_t n = 4, size = sizeof out;
    n += octets(in + n, params, sizeof params);
    n += octets(in + n, blob.at, blob.size);
    in[2] = (n - 4) >> 8, in[3] = n - 4;
    int err = IOConnectCallStructMethod(port, 0x55, in, n, out, &size);
    dump(what, err, out, size);
}

int main(void)
{
    void *aks = dlopen("/System/Library/PrivateFrameworks/AppleKeyStore.framework/AppleKeyStore", RTLD_NOW);
    int (*verifier_size)(uint64_t *) = dlsym(aks, "aks_fv_get_verifier_size");
    int (*token_size)(uint64_t *) = dlsym(aks, "aks_fv_get_access_token_size");
    int (*owners)(void *) = dlsym(aks, "aks_fv_owners_exist");
    int (*new_verifier)(uint32_t, Data *, const uint8_t *, Data *) = dlsym(aks, "aks_fv_new_verifier");
    int (*new_token)(Data *, Data *, const uint8_t *, Data *) = dlsym(aks, "aks_fv_new_access_token");
    int (*unbound)(Data *, bool *) = dlsym(aks, "aks_fv_is_access_token_unbound");
    int (*verify)(Data *, Data *, Data *, Data *, uint32_t) = dlsym(aks, "aks_fv_verify_user_opts");
    uint64_t size = 0;
    int err = verifier_size(&size);
    printf("verifier size %x %llu\n", err, size);
    err = token_size(&size);
    printf("token size %x %llu\n", err, size);
    printf("owners exist %x\n", owners(nullptr));
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleKeyStore"));
    io_connect_t port = 0;
    printf("open %x\n", IOServiceOpen(s, mach_task_self(), 0, &port));
    IOConnectCallStructMethod(port, 0, nullptr, 0, nullptr, nullptr);

    static uint8_t id[16] = "GoldenGate-probe", group[16] = "GoldenGate-group", blob[2048], token[2048];
    char secret[] = "probe-secret", wrong[] = "other-secret";
    Data password = {secret, sizeof secret - 1}, bad = {wrong, sizeof wrong - 1}, v = {blob, sizeof blob}, t = {token, sizeof token};
    err = new_verifier(0, &password, id, &v);
    dump("new verifier", err, blob, v.size);
    if (!err) state(port, "verifier state", v);
    Data *orders[2][2] = {{&v, &password}, {&password, &v}};
    for (int i = 0; i < 2 && !err; i++) {
        t.size = sizeof token;
        int e = new_token(orders[i][0], orders[i][1], group, &t);
        dump(i ? "new token, secret first" : "new token, verifier first", e, token, t.size);
        if (e) continue;
        bool free = false;
        e = unbound(&t, &free);
        printf("unbound %x %d\n", e, free);
        state(port, "token state", t);
        for (int order = 0; order < 2; order++) {
            e = order ? verify(&v, &password, &t, nullptr, 0) : verify(&password, &v, &t, nullptr, 0);
            printf("verify order %d right password %x\n", order, e);
            e = order ? verify(&v, &bad, &t, nullptr, 0) : verify(&bad, &v, &t, nullptr, 0);
            printf("verify order %d wrong password %x\n", order, e);
        }
        state(port, "verifier state after", v);
        break;
    }

    void *apfs = dlopen("/System/Library/PrivateFrameworks/APFS.framework/APFS", RTLD_NOW);
    int (*vek)(const char *, uint8_t *, uint8_t *) = dlsym(apfs, "APFSVolumeGetVEKState");
    int (*progress)(const char *, CFTypeRef *) = dlsym(apfs, "APFSVolumeQueryCryptoProgress");
    int (*list)(const char *, CFTypeRef *) = dlsym(apfs, "APFSVolumeListUUIDsOfUnlockRecords");
    int (*record)(const char *, CFUUIDBytes *, CFTypeRef *) = dlsym(apfs, "APFSVolumeGetUnlockRecord");
    static const char *const volumes[] = {"disk2s1", "disk2s2", "disk2s5", "disk3s1", "disk3s5"};
    for (size_t i = 0; i < sizeof volumes / sizeof *volumes; i++) {
        uint8_t a = 9, b = 9;
        CFTypeRef info = nullptr, records = nullptr;
        int e = vek(volumes[i], &a, &b), q = progress(volumes[i], &info), l = list(volumes[i], &records);
        printf("%s vek state %x %d %d progress %x list %x\n", volumes[i], e, a, b, q, l);
        fflush(stdout);
        if (info) CFShow(info);
        for (CFIndex k = 0; !l && records && k < CFArrayGetCount(records); k++) {
            CFUUIDRef one = CFUUIDCreateFromString(nullptr, CFArrayGetValueAtIndex(records, k));
            CFUUIDBytes bytes = CFUUIDGetUUIDBytes(one);
            CFDataRef data = nullptr;
            e = record(volumes[i], &bytes, (CFTypeRef *)&data);
            printf("record %x size %ld\n", e, data ? CFDataGetLength(data) : 0);
            if (data) state(port, "record state", (Data){(void *)CFDataGetBytePtr(data), CFDataGetLength(data)});
        }
    }
}
