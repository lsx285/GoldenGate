#include "mig.h"

u32 key_store(void *, u32 id, const u64 *scalar, u32 ns, const u8 *, u64, u8 *out, u64 *room, u64 *, u32 *)
{
    enum { START, FILEVAULT = 84, IDENTITY_STATUS = 0x1A, UNSUPPORTED = 0xE00002C7 };
    static const u8 unprovisioned[29] = {0x30, 27, 4, 25, 0x30, 23, 4, 21};
    u64 want = *room;
    *room = 0;
    if (id == START) return 0;
    if (id == FILEVAULT && ns == 4 && scalar[0] == IDENTITY_STATUS && want >= sizeof unprovisioned) {
        memcpy(out, unprovisioned, *room = sizeof unprovisioned);
        return 0;
    }
    tracef("[%u] key store method %u command %llx\n", task->pid, id, ns ? scalar[0] : 0);
    return UNSUPPORTED;
}
