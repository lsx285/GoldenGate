#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <unistd.h>

static void show(const char *name, kern_return_t err, const unsigned char *p, size_t n)
{
    printf("%s: %08x, %zu bytes:", name, err, n);
    for (size_t i = 0; i < n && i < 256; i++) printf(" %02x", p[i]);
    putchar('\n');
}

int main(void)
{
    enum { FILEVAULT = 84 };
    static const unsigned char empty[] = {0x30, 8, 4, 0, 4, 0, 4, 0, 4, 0};
    static const int commands[] = {0x11, 0x1A};
    io_connect_t c = 0;
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleKeyStore"));
    kern_return_t err = IOServiceOpen(s, mach_task_self(), 0, &c);
    printf("uid %d, service %x, open %08x\n", getuid(), s, err);
    if (err) return 1;
    show("start", IOConnectCallMethod(c, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, nullptr, nullptr), nullptr, 0);
    for (size_t i = 0; i < sizeof commands / sizeof *commands; i++) {
        unsigned char out[4096] = {};
        size_t n = sizeof out;
        uint64_t in[] = {commands[i], 0, (uint64_t)empty, sizeof empty};
        char name[32];
        snprintf(name, sizeof name, "command %x", commands[i]);
        err = IOConnectCallMethod(c, FILEVAULT, in, 4, nullptr, 0, nullptr, nullptr, out, &n);
        show(name, err, out, err ? 0 : n);
    }
}
