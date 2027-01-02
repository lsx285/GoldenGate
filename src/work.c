#include "file.h"

enum {
    OVERCOMMIT = 0x10000, REUSE = 0x20000, NEWSPI = 0x40000, EVENTS = 0x80000, MANAGER = 0x100000, TSD_SET = 0x200000, WORKLOOP = 0x400000, COOPERATIVE = 0x1000000, QOS = 0x4000,
    MANAGER_NOTE = 0x02000000, GUARD = PAGE, STACK = 512 << 10, OFFSET = 12 << 10, LIST = 16 * 72, MAX_WORKERS = 512, HOT_TIME = 400000, EXIT_EVENTS = -1,
};

static Ret ok(u64 v) { return (Ret){.v0 = v}; }
static Ret fail(i32 e) { return (Ret){.err = e}; }

static u32 cpus(void)
{
    static u32 n;
    return n ? n : (n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
}

static bool has_note(const Kq *q, bool manager)
{
    for (const Note *n = q->head; n; n = n->active_next)
        if (!(n->qos & MANAGER_NOTE) == !manager) return true;
    return false;
}

static u32 note_qos(const Kq *q)
{
    for (const Note *n = q->head; n; n = n->active_next) {
        u32 bits = (u32)n->qos >> 8 & 0x3F;
        if (!(n->qos & MANAGER_NOTE) && bits) return 32 - _lzcnt_u32(bits);
    }
    return 4;
}

static bool take(u32 *jobs)
{
    for (u32 v; (v = *(volatile u32 *)jobs);)
        if ((u32)_InterlockedCompareExchange((volatile long *)jobs, (long)(v - 1), (long)v) == v) return true;
    return false;
}

static bool assign(Task *t, Thread *h, bool commit)
{
    Pool *p = &t->pool;
    Kq *q = p->kq;
    if (q && !q->owner && has_note(q, true)) {
        if (commit) q->owner = h, h->work = WORK_EVENTS, h->loop = q, h->work_flags = EVENTS | NEWSPI | MANAGER;
        return true;
    }
    if (q && !q->servicer && has_note(q, false)) {
        if (commit) q->servicer = h, h->work = WORK_EVENTS, h->loop = q, h->work_flags = EVENTS | NEWSPI | QOS | note_qos(q);
        return true;
    }
    Kq *best = nullptr;
    for (Kq **at = &p->ready; (q = *at);) {
        if (!q->head) {
            q->listed = false;
            *at = q->ready_next;
            continue;
        }
        if (!q->servicer && !q->owner && (!best || q->qos > best->qos)) best = q;
        at = &q->ready_next;
    }
    u32 room = p->nactive < cpus(), qos = 0;
    for (u32 i = 7; i && !qos; i--)
        if (p->plain[1][i] || (room && (p->plain[0][i] || p->coop[i]))) qos = i;
    if (best && max(best->qos, 1u) >= qos) {
        if (commit) {
            best->servicer = h;
            h->work = WORK_LOOP;
            h->loop = best;
            h->work_flags = EVENTS | WORKLOOP | NEWSPI | QOS | max(best->qos, 1u) | (best->overcommit ? OVERCOMMIT : 0);
        }
        return true;
    }
    if (!qos) return false;
    if (!commit) return true;
    bool plain = !p->plain[1][qos] && take(&p->plain[0][qos]);
    if (!p->plain[1][qos] && !plain && !p->coop[qos]) return assign(t, h, true);
    h->work = WORK_PLAIN;
    h->loop = nullptr;
    h->work_flags = NEWSPI | QOS | qos;
    if (p->plain[1][qos]) {
        p->plain[1][qos]--;
        h->work_flags |= OVERCOMMIT;
        return true;
    }
    if (!plain) p->coop[qos]--, h->work_flags |= COOPERATIVE;
    h->active = true;
    p->nactive++;
    return true;
}

typedef union {
    i64 all;
    struct {
        u16 jobs, qos, spinning, recalled;
    };
} Hot;

static bool recall(Pool *p)
{
    for (Hot v = {p->hot}, to;; v.all = p->hot) {
        if (v.spinning <= v.jobs + v.recalled) return false;
        to = v;
        to.recalled++;
        if (_InterlockedCompareExchange64(&p->hot, to.all, v.all) == v.all) return true;
    }
}

static u32 offer(Pool *p, u32 n, u32 qos)
{
    for (Hot v = {p->hot}, to;; v.all = p->hot) {
        u32 room = v.spinning - v.jobs - v.recalled, take = min(n, room);
        if (!take || (v.jobs && v.qos != qos)) return 0;
        to = v;
        to.jobs += take, to.qos = (u16)qos;
        if (_InterlockedCompareExchange64(&p->hot, to.all, v.all) == v.all) return take;
    }
}

static bool claim(Thread *h)
{
    Pool *p = &h->task->pool;
    if (p->behind) return false;
    for (u32 i = 7; i; i--) {
        if (p->plain[1][i] | p->coop[i]) return false;
        if (!take(&p->plain[0][i])) continue;
        h->work_flags = NEWSPI | QOS | i;
        return true;
    }
    Hot v, to = {.spinning = 1};
    _InterlockedExchangeAdd64(&p->hot, to.all);
    for (u64 end = __rdtsc() + HOT_TIME;;) {
        bool late = __rdtsc() >= end;
        v.all = p->hot;
        if (!v.jobs && !v.recalled && !late) {
            _umonitor((void *)&p->hot);
            if (p->hot == v.all) _umwait(1, end);
            continue;
        }
        to = v;
        to.spinning--;
        if (v.recalled) to.recalled--;
        else if (v.jobs) to.jobs--;
        if (_InterlockedCompareExchange64(&p->hot, to.all, v.all) != v.all) continue;
        if (v.recalled || !v.jobs) return false;
        h->work_flags = NEWSPI | QOS | v.qos;
        return true;
    }
}

void pool_kick(Task *t)
{
    Pool *p = &t->pool;
    if (!p->open || t->dying) return;
    while (!p->waking && assign(t, nullptr, false)) {
        Thread *h = p->idle;
        if (!h) {
            p->behind = true;
            if (!recall(p) && !p->creating && p->nthreads < MAX_WORKERS) {
                p->creating = 1;
                wake_all(&t->control);
            }
            return;
        }
        p->idle = h->idle_next;
        if (!assign(t, h, true)) {
            h->idle_next = p->idle;
            p->idle = h;
            return;
        }
        p->waking = h;
        wake_all(h);
    }
}

static void finish(Thread *h)
{
    Pool *p = &h->task->pool;
    if (h->active) h->active = false, p->nactive--;
    if (h->loop) {
        if (h->loop->servicer == h) h->loop->servicer = nullptr;
        if (h->loop->kind == KQ_POOL && h->loop->owner == h) h->loop->owner = nullptr;
    }
    h->loop = nullptr;
    h->work = WORK_NONE;
}

void pool_exit(Thread *h)
{
    if (!h->stack) return;
    Thread **p = &h->task->pool.idle;
    while (*p && *p != h) p = &(*p)->idle_next;
    if (*p) *p = h->idle_next;
    finish(h);
    if (h->task->pool.waking == h) h->task->pool.waking = nullptr;
    if (!--h->task->pool.nthreads) h->task->pool.hot = 0;
    h->stack = 0;
}

static void enter(Cpu *c, Thread *h, u64 errors)
{
    u64 self_at = h->stack + STACK + GUARD + OFFSET, list = self_at - LIST, top = self_at & ~15ull;
    u32 flags = h->work_flags | (h->used ? REUSE : 0) | TSD_SET;
    i64 n = 0;
    u64 events = 0;
    if (h->work == WORK_EXIT) {
        n = EXIT_EVENTS;
        flags = QOS | 1 | REUSE | TSD_SET | NEWSPI;
        if (!h->used) flags &= ~REUSE;
    } else if (h->work != WORK_PLAIN) {
        top = list - 16;
        *(u64 *)(list - 8) = h->loop->id;
        n = errors;
        n += pool_events(h->loop, list + errors * 72, (u32)(16 - errors), &top, flags & MANAGER ? 1 : h->loop->kind == KQ_POOL ? 2 : 0);
        events = list;
        if (h->loop->servicer == h && h->loop->kind == KQ_POOL) h->loop->servicer = nullptr;
    }
    memset(c->x, 0, sizeof c->x);
    c->x[0] = self_at;
    c->x[1] = h->port;
    c->x[2] = h->stack + GUARD;
    c->x[3] = events;
    c->x[4] = flags;
    c->x[5] = (u32)n;
    c->x[31] = top & ~15ull;
    c->tpidrro = self_at + starts.tsd;
    c->pc = starts.worker;
    h->pthread = self_at;
}

static void park(Cpu *c)
{
    Thread *h = self;
    Pool *p = &h->task->pool;
    for (;;) {
        finish(h);
        p->behind = false;
        if (!assign(h->task, h, true)) {
            h->idle_next = p->idle;
            p->idle = h;
            while (h->work == WORK_NONE) {
                i32 r = sleep_on(h, mach_time() + 5000000000);
                if (h->work != WORK_NONE || !r) continue;
                if (h->task->dying) {
                    unlock();
                    ExitThread(0);
                }
                Thread **i = &p->idle;
                while (*i != h) i = &(*i)->idle_next;
                *i = h->idle_next;
                h->work = WORK_EXIT;
            }
            if (p->waking == h) p->waking = nullptr;
        }
        enter(c, h, 0);
        if ((h->work == WORK_EVENTS || h->work == WORK_LOOP) && !c->x[5]) continue;
        h->used = true;
        pool_kick(h->task);
        return;
    }
}

static DWORD WINAPI worker(void *arg)
{
    Cpu *c = arg;
    lock();
    Task *t = task;
    Thread *h = self = thread_new(t);
    h->wintid = GetCurrentThreadId();
    h->sigmask = ~0u;
    h->stack = c->ex_addr;
    h->port = give_right(t, h->self, RIGHT_SEND);
    c->ex_addr = 0;
    t->pool.creating = 0;
    t->pool.nthreads++;
    park(c);
    unlock();
    run(c);
    return 0;
}

void pool_create(Task *t)
{
    (void)t;
    u64 stack = vm_map(0, GUARD + STACK + OFFSET + starts.size, PROT_R | PROT_W, 0, nullptr, 0, 0, 30);
    if (!stack) die("out of memory for worker threads");
    vm_protect(stack, GUARD, 0);
    vm_touch((void *)(stack + STACK), GUARD + OFFSET + starts.size);
    Cpu *c = _aligned_malloc(sizeof *c, 64);
    memset(c, 0, sizeof *c);
    c->ex_addr = stack;
    HANDLE h = CreateThread(nullptr, 1 << 20, worker, c, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!h) die("cannot create a worker thread (%lu)", GetLastError());
    CloseHandle(h);
}

static Ret back_to_pool(Cpu *c, u64 list, u32 n)
{
    Thread *h = self;
    vm_touch((void *)(h->stack + STACK - 32768), GUARD + OFFSET + 32768);
    lock();
    Kq *q = h->loop;
    u32 errors = 0;
    if (list && n && q) {
        u64 out = h->stack + STACK + GUARD + OFFSET - LIST;
        kq_change(q, (const u64 *)list, n, 72, out, 16, &errors);
        if (errors || (q->head && !q->owner)) {
            enter(c, h, errors);
            if (c->x[5]) {
                pool_kick(task);
                unlock();
                return (Ret){.err = -1};
            }
        }
    }
    park(c);
    unlock();
    return (Ret){.err = -1};
}

static u32 qos_of(u64 pri)
{
    u32 bits = (u32)pri >> 8 & 0x3F;
    return bits ? 32 - _lzcnt_u32(bits) : 4;
}

Ret pool_call(Cpu *c, u32 n, const u64 *a, bool *known)
{
    if (n == 367) {
        lock();
        task->pool.open = true;
        unlock();
        return ok(0);
    }
    if (n != 368) {
        *known = false;
        return fail(ENOSYS);
    }
    Pool *p = &task->pool;
    switch (a[0]) {
    case 0x4:
        if (self->work == WORK_PLAIN && self->active && claim(self)) {
            enter(c, self, 0);
            return (Ret){.err = -1};
        }
        return back_to_pool(c, 0, 0);
    case 0x40: case 0x100: return back_to_pool(c, a[1], (u32)a[2]);
    case 0x10: case 0x80: case 0x400: return ok(0);
    case 0x20: case 0x30: {
        u32 want = (u32)a[2];
        u32 qos = qos_of(a[3]);
        if (!(a[3] & 0x88000000)) {
            if (!(want -= offer(p, want, qos))) return ok(0);
            _InterlockedExchangeAdd((volatile long *)&p->plain[0][qos], (long)want);
            if (p->open && p->nactive >= cpus()) return ok(0);
        }
        lock();
        if (a[3] & 0x08000000) p->coop[qos] += want;
        else if (a[3] & 0x80000000) p->plain[1][qos] += want;
        p->open = true;
        pool_kick(task);
        unlock();
        return ok(0);
    }
    case 0x200: return ok(p->nactive > cpus());
    }
    return fail(EINVAL);
}
