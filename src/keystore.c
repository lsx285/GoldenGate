#include "mig.h"
#include <bcrypt.h>

enum { TOKEN = 1, VERIFIER, UNBOUND = 1 << 27, ROUNDS = 100000, BAD_ARGUMENT = 0xE00002C2, NOT_PRIVILEGED = 0xE00002C1, UNSUPPORTED = 0xE00002C7, WRONG_PASSWORD = 0xE00002CE };

typedef struct {
    const u8 *at;
    u64 size;
} Bytes;

typedef struct {
    u32 type, flags, rounds, reserved;
    u8 id[16], salt[32], check[32];
} Blob;

static u32 parts(const u8 *at, u64 n, Bytes *part, u32 max)
{
    const u8 *end = at + n;
    for (u32 count = 0, depth = 0;; depth = 1) {
        if (at == end) return depth ? count : 0;
        if (end - at < 2 || *at++ != (depth ? 4 : 0x30)) return 0;
        u64 size = *at++;
        if (size > 0x7F) {
            u32 bytes = size & 0x7F;
            if (bytes > 2 || end - at < bytes) return 0;
            for (size = 0; bytes; bytes--) size = size << 8 | *at++;
        }
        if (size > (u64)(end - at)) return 0;
        if (!depth) {
            end = at + size;
            continue;
        }
        if (count == max) return 0;
        part[count++] = (Bytes){at, size};
        at += size;
    }
}

static bool derive(Bytes password, const Blob *b, u8 out[32])
{
    unlock();
    NTSTATUS st = BCryptDeriveKeyPBKDF2(BCRYPT_HMAC_SHA512_ALG_HANDLE, (u8 *)password.at, (ULONG)password.size, (u8 *)b->salt, sizeof b->salt, b->rounds, out, 32, 0);
    lock();
    return st >= 0;
}

static bool load(Bytes from, u32 type, Blob *b)
{
    if (from.size != sizeof *b) return false;
    memcpy(b, from.at, sizeof *b);
    return b->type == type;
}

static u32 check(Bytes password, Bytes verifier)
{
    Blob b;
    u8 key[32], differ = 0;
    if (!load(verifier, VERIFIER, &b) || b.rounds != ROUNDS || !derive(password, &b, key)) return BAD_ARGUMENT;
    for (u32 i = 0; i < sizeof key; i++) differ |= key[i] ^ b.check[i];
    return differ ? WRONG_PASSWORD : 0;
}

static u32 create(Blob *b, u32 type, Bytes id)
{
    *b = (Blob){.type = type};
    if (id.size != sizeof b->id || BCryptGenRandom(nullptr, b->salt, sizeof b->salt, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return BAD_ARGUMENT;
    memcpy(b->id, id.at, sizeof b->id);
    return 0;
}

static u32 create_verifier(Blob *b, Bytes password, Bytes id)
{
    u32 err = create(b, VERIFIER, id);
    b->rounds = ROUNDS;
    return err ? err : derive(password, b, b->check) ? 0 : BAD_ARGUMENT;
}

static u32 give(const void *from, u32 n, u8 *out, u64 want, u64 *room)
{
    if (want < n + 2) return BAD_ARGUMENT;
    out[0] = 0x30, out[1] = (u8)n;
    memcpy(out + 2, from, n);
    *room = n + 2;
    return 0;
}

static u32 give_blob(const Blob *b, u8 *out, u64 want, u64 *room)
{
    u8 body[2 + sizeof *b] = {4, sizeof *b};
    static_assert(sizeof body < 128);
    memcpy(body + 2, b, sizeof *b);
    return give(body, sizeof body, out, want, room);
}

static u32 describe(Bytes from, u8 *out, u64 want, u64 *room)
{
    Blob b;
    if (!load(from, TOKEN, &b) && !load(from, VERIFIER, &b)) return BAD_ARGUMENT;
    u8 text[] = {
        0x31, 77,
        0x30, 7, 12, 2, 'k', 't', 2, 1, (u8)b.type,
        0x30, 23, 12, 3, 'k', 'i', 'd', 4, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x30, 22, 12, 2, 'i', 'd', 4, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x30, 9, 12, 1, 'f', 2, 4, (u8)(b.flags >> 24), (u8)(b.flags >> 16), (u8)(b.flags >> 8), (u8)b.flags,
        0x30, 14, 12, 2, 's', 'r', 4, 8, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    text[1] = sizeof text - 2;
    memcpy(text + 20, b.id, 16);
    memcpy(text + 44, b.id, 16);
    if (want < sizeof text) return BAD_ARGUMENT;
    memcpy(out, text, *room = sizeof text);
    return 0;
}

u32 key_store(void *, u32 id, const u64 *scalar, u32 ns, const u8 *in, u64 n, u8 *out, u64 *room, u64 *result, u32 *nresult)
{
    enum { START, NEW_TOKEN = 74, VERIFY, NEW_VERIFIER, CHANGE_VERIFIER, BLOB_SIZE, PROTECT = 84, BLOB_STATE, BIND = 3, OWNERS = 0x11, IDENTITY_STATUS = 0x1A, NO_OWNERSHIP = 0xE00002E6 };
    enum { PASSWORD = 1, OLD_VERIFIER, NEW_ID, NEW_PASSWORD };
    static const u8 unprovisioned[] = {4, 25, 0x30, 23, 4, 21, [26] = 0};
    u64 want = *room;
    *room = 0;
    if (id == START) return 0;
    if (id < NEW_TOKEN || id > BLOB_STATE || (id > BLOB_SIZE && id < PROTECT)) {
        tracef("[%u] key store method %u\n", task->pid, id);
        return UNSUPPORTED;
    }
    if (id == PROTECT && ns && scalar[0] == OWNERS) return NO_OWNERSHIP;
    if (id == PROTECT && ns && scalar[0] == IDENTITY_STATUS) return give(unprovisioned, sizeof unprovisioned, out, want, room);
    if (task->cred.euid) return NOT_PRIVILEGED;
    if (id == BLOB_SIZE) return result[0] = sizeof(Blob), *nresult = 1, 0;
    u32 at = id == NEW_VERIFIER ? 1 : id == PROTECT ? 2 : 0;
    if (id != BLOB_STATE && ns < at + 2) return BAD_ARGUMENT;
    Bytes p[5] = {};
    u32 count = id == BLOB_STATE ? parts(in, n, p, 5) : parts((const u8 *)scalar[at], scalar[at + 1], p, 5), err = 0;
    Blob b = {};
    switch (id) {
    case BLOB_STATE: return describe(p[1], out, want, room);
    case VERIFY: return (err = check(p[PASSWORD], p[OLD_VERIFIER])) ? err : give(nullptr, 0, out, want, room);
    case NEW_VERIFIER: err = create_verifier(&b, p[PASSWORD], p[2]); break;
    case CHANGE_VERIFIER:
        err = count < 5 ? BAD_ARGUMENT : check(p[PASSWORD], p[OLD_VERIFIER]);
        if (!err) err = create_verifier(&b, p[NEW_PASSWORD], p[NEW_ID]);
        break;
    case NEW_TOKEN:
        err = create(&b, TOKEN, p[NEW_ID]);
        if (!p[PASSWORD].size && !p[OLD_VERIFIER].size) b.flags = UNBOUND;
        else if (!err) err = check(p[PASSWORD], p[OLD_VERIFIER]);
        break;
    case PROTECT:
        if (scalar[0] == BIND) {
            err = load(p[3], TOKEN, &b) ? check(p[PASSWORD], p[OLD_VERIFIER]) : BAD_ARGUMENT;
            b.flags &= ~UNBOUND;
            break;
        }
        tracef("[%u] key store protection %llu\n", task->pid, scalar[0]);
        return UNSUPPORTED;
    }
    return err ? err : give_blob(&b, out, want, room);
}
