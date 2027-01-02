#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static io_connect_t gpu;

static void bytes(const char *name, const void *p, size_t n)
{
    if (!p || !n) return;
    printf("  %s %zu:", name, n);
    for (size_t i = 0; i < n; i++) printf("%s%02x", i % 4 ? "" : " ", ((const unsigned char *)p)[i]);
    printf("\n");
}

static void scalars(const char *name, const uint64_t *p, uint32_t n)
{
    if (!p || !n) return;
    printf("  %s:", name);
    for (uint32_t i = 0; i < n; i++) printf(" %llx", p[i]);
    printf("\n");
}

static void memory(const char *when)
{
    printf("MEMORY %s\n", when);
    for (mach_vm_address_t at = 0;;) {
        mach_vm_size_t size;
        vm_region_submap_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_SUBMAP_INFO_COUNT_64;
        natural_t depth = 9;
        if (mach_vm_region_recurse(mach_task_self(), &at, &size, &depth, (vm_region_recurse_info_t)&info, &count)) break;
        if ((info.user_tag == VM_MEMORY_IOKIT || info.user_tag == VM_MEMORY_IOACCELERATOR) && info.protection & VM_PROT_WRITE) {
            printf(" region %llx size %llx tag %u prot %x\n", at, size, info.user_tag, info.protection);
            static const char zero[32];
            for (mach_vm_size_t i = 0, lines = 0; i < size && lines < 1024; i += 32)
                if (memcmp((char *)at + i, i ? (char *)at + i - 32 : zero, 32)) {
                        char name[32];
                        snprintf(name, sizeof name, "+%llx", i);
                        bytes(name, (char *)at + i, 32);
                        lines++;
                    }
        }
        at += size;
    }
    fflush(stdout);
}

__attribute__((visibility("default"))) void gpu_memory(const char *when)
{
    pthread_mutex_lock(&gate);
    memory(when);
    pthread_mutex_unlock(&gate);
}

static kern_return_t open_(io_service_t s, task_port_t t, uint32_t type, io_connect_t *c)
{
    kern_return_t r = IOServiceOpen(s, t, type, c);
    io_name_t name = "";
    IOObjectGetClass(s, name);
    printf("OPEN %s type %x = %x port %x\n", name, type, r, *c);
    if (strstr(name, "GPU")) gpu = *c;
    return r;
}

static kern_return_t method(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t nin, const void *is, size_t ns, uint64_t *out, uint32_t *nout, void *os, size_t *no)
{
    size_t room = no ? *no : 0;
    kern_return_t r = IOConnectCallMethod(c, sel, in, nin, is, ns, out, nout, os, no);
    if (c != gpu) return r;
    pthread_mutex_lock(&gate);
    printf("METHOD %x = %x room %zu\n", sel, r, room);
    scalars("in", in, nin), bytes("struct in", is, ns), scalars("out", out, nout ? *nout : 0), bytes("struct out", os, no ? *no : 0);
    pthread_mutex_unlock(&gate);
    return r;
}

static kern_return_t scalar(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t nin, uint64_t *out, uint32_t *nout)
{
    return method(c, sel, in, nin, nullptr, 0, out, nout, nullptr, nullptr);
}

static kern_return_t structure(io_connect_t c, uint32_t sel, const void *is, size_t ns, void *os, size_t *no)
{
    return method(c, sel, nullptr, 0, is, ns, nullptr, nullptr, os, no);
}

static kern_return_t async(io_connect_t c, uint32_t sel, mach_port_t wake, uint64_t *ref, uint32_t nref, const uint64_t *in, uint32_t nin, const void *is, size_t ns, uint64_t *out, uint32_t *nout, void *os, size_t *no)
{
    kern_return_t r = IOConnectCallAsyncMethod(c, sel, wake, ref, nref, in, nin, is, ns, out, nout, os, no);
    if (c != gpu) return r;
    pthread_mutex_lock(&gate);
    printf("ASYNC %x = %x port %x\n", sel, r, wake);
    scalars("ref", ref, nref), scalars("in", in, nin), bytes("struct in", is, ns), scalars("out", out, nout ? *nout : 0), bytes("struct out", os, no ? *no : 0);
    pthread_mutex_unlock(&gate);
    return r;
}

static kern_return_t notify(io_connect_t c, uint32_t type, mach_port_t port, uintptr_t ref)
{
    kern_return_t r = IOConnectSetNotificationPort(c, type, port, ref);
    if (c == gpu) printf("NOTIFY type %x port %x ref %lx = %x\n", type, port, ref, r);
    return r;
}

static kern_return_t map(io_connect_t c, uint32_t type, task_port_t t, mach_vm_address_t *at, mach_vm_size_t *size, IOOptionBits o)
{
    kern_return_t r = IOConnectMapMemory64(c, type, t, at, size, o);
    if (c == gpu) printf("MAP type %x options %x = %x at %llx size %llx\n", type, o, r, *at, *size);
    return r;
}

static void peek(uintptr_t p)
{
    mach_vm_address_t at = p;
    mach_vm_size_t size;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t name;
    if (p < 0x100000000 || mach_vm_region(mach_task_self(), &at, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &name) || at > p || !(info.protection & VM_PROT_READ)) return;
    bytes("->", (void *)p, at + size - p < 128 ? at + size - p : 128);
}

static kern_return_t trap(io_connect_t c, uint32_t i, int n, uintptr_t a, uintptr_t b, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g)
{
    bool submit = c == gpu && !i;
    if (submit) pthread_mutex_lock(&gate), memory("submit"), bytes("args", (void *)e, b);
    kern_return_t r = IOConnectTrap6(c, i, a, b, d, e, f, g);
    if (c != gpu) return r;
    if (!submit) pthread_mutex_lock(&gate);
    printf("TRAP%d %x (%lx %lx %lx %lx %lx %lx) = %x\n", n, i, a, b, d, e, f, g, r);
    if (n > 0) peek(a);
    if (n > 1) peek(b);
    if (n > 2) peek(d);
    if (n > 3) peek(e);
    pthread_mutex_unlock(&gate);
    return r;
}

static kern_return_t trap0(io_connect_t c, uint32_t i) { return trap(c, i, 0, 0, 0, 0, 0, 0, 0); }
static kern_return_t trap1(io_connect_t c, uint32_t i, uintptr_t a) { return trap(c, i, 1, a, 0, 0, 0, 0, 0); }
static kern_return_t trap2(io_connect_t c, uint32_t i, uintptr_t a, uintptr_t b) { return trap(c, i, 2, a, b, 0, 0, 0, 0); }
static kern_return_t trap3(io_connect_t c, uint32_t i, uintptr_t a, uintptr_t b, uintptr_t d) { return trap(c, i, 3, a, b, d, 0, 0, 0); }
static kern_return_t trap4(io_connect_t c, uint32_t i, uintptr_t a, uintptr_t b, uintptr_t d, uintptr_t e) { return trap(c, i, 4, a, b, d, e, 0, 0); }
static kern_return_t trap5(io_connect_t c, uint32_t i, uintptr_t a, uintptr_t b, uintptr_t d, uintptr_t e, uintptr_t f) { return trap(c, i, 5, a, b, d, e, f, 0); }

#define SWAP(to, from) __attribute__((used, section("__DATA,__interpose"))) static const struct { const void *a, *b; } swap_##from = {to, from}
SWAP(open_, IOServiceOpen);
SWAP(method, IOConnectCallMethod);
SWAP(scalar, IOConnectCallScalarMethod);
SWAP(structure, IOConnectCallStructMethod);
SWAP(async, IOConnectCallAsyncMethod);
SWAP(notify, IOConnectSetNotificationPort);
SWAP(map, IOConnectMapMemory64);
SWAP(trap0, IOConnectTrap0);
SWAP(trap1, IOConnectTrap1);
SWAP(trap2, IOConnectTrap2);
SWAP(trap3, IOConnectTrap3);
SWAP(trap4, IOConnectTrap4);
SWAP(trap5, IOConnectTrap5);
