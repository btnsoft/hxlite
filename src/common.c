/* Shared infrastructure, see common.h for the contracts.
 *
 * Sections: memory, arena, buffers, ordering hash, atoms, UTF-8, sources, numbers, diagnostics.
 *
 * Nothing here returns an allocation failure: mem_oom leaves by longjmp to the recovery point of
 * the entry function that is running. Every function that may allocate is written so that the
 * structures it changes are valid whenever that can happen. */
#include "common.h"

#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- memory ---- */

void mem_init(Mem *m) {
    memset(m, 0, sizeof *m);
    m->head.prev = m->head.next = &m->head;
    m->fail_after = -1;
}

_Noreturn void mem_oom(Mem *m) {
    if (m->oom)
        mem_longjmp(*m->oom);
    /* Unreachable by construction: every entry point installs a recovery point. */
    fputs("hxl: allocation outside a protected region\n", stderr);
    exit(70);
}

/* Small blocks are not returned to the system at once: programs ask for the same few sizes again
 * and again. MEM_IDLE is the most that is kept, in bytes. It never counts against a limit. With
 * -DMEM_IDLE=0, or under AddressSanitizer, every block goes back, so that late uses are found. */
#if !defined(MEM_IDLE) && defined(__SANITIZE_ADDRESS__)
#define MEM_IDLE 0
#elif !defined(MEM_IDLE) && defined(__has_feature)
#if __has_feature(address_sanitizer)
#define MEM_IDLE 0
#endif
#endif
#ifndef MEM_IDLE
#define MEM_IDLE (8u << 20)
#endif
/* Totals include the header. Blocks of up to MAX_UNITS units have a list in Mem.spare. */
#define UNITS(total) (((total) + 15u) / 16u)
#define MAX_UNITS (sizeof((Mem *)0)->spare / sizeof *((Mem *)0)->spare - 1)

/* What the system is asked for. A block that may end up in a spare list has the whole size of its
 * class, so that the next owner can use all of it. */
static size_t system_size(size_t total) {
    size_t units = UNITS(total);
    return units <= MAX_UNITS ? units * 16 : total;
}

void mem_drop_arrays(Mem *m) {
#if HXL_ARRAY_POOL
    for (size_t i = 0; i < sizeof m->arrays / sizeof *m->arrays; i++) {
        while (m->arrays[i]) {
            MemHdr *h = m->arrays[i];
            m->arrays[i] = h->next;
            m->idle -= h->size + sizeof *h;
            free(h);
        }
    }
#else
    (void)m;
#endif
}

static void drop_idle(Mem *m) {
    mem_drop_arrays(m);
    for (size_t i = 0; i <= MAX_UNITS; i++) {
        while (m->spare[i]) {
            MemHdr *h = m->spare[i];
            m->spare[i] = h->next;
            free(h);
        }
    }
    m->idle = 0;
}

/* Idle blocks make way when they would exceed a limit together with more bytes in use. */
static void drop_idle_for(Mem *m, size_t more) {
    size_t idle = 0;
    bool tight = false;
    for (Mem *q = m; q; q = q->up) {
        idle += q->idle;
        if (q->limit && q->used + idle + more > q->limit)
            tight = true;
    }
    if (!tight || !idle)
        return;
    for (Mem *q = m; q; q = q->up)
        drop_idle(q);
}

static void reclaim_unused(Mem *m) {
    for (; m; m = m->up) {
        if (m->reclaim)
            m->reclaim(m);
    }
}

/* A new block of the system. NULL when there is none even after giving back what is not in use. */
static MemHdr *try_system_block(Mem *m, size_t total) {
    drop_idle_for(m, total);
    MemHdr *h = malloc(system_size(total));
    if (h)
        return h;
    reclaim_unused(m);
    drop_idle(m);
    return malloc(system_size(total));
}

/* Whether n more bytes fit every limit from here upwards. Counts down the test hook. */
static bool may_alloc(Mem *m, size_t n) {
    if (m->fail_after >= 0) {
        if (m->fail_after == 0)
            return false;
        m->fail_after--;
    }
    for (Mem *q = m; q; q = q->up) {
        if (n > SIZE_MAX - q->used)
            return false;
        if (q->limit && q->used + n > q->limit) {
            reclaim_unused(m);
            return n <= mem_left(m);
        }
    }
    return true;
}

/* Books a change of `less` bytes to `more` here and in every owner above. */
static void charge(Mem *m, size_t less, size_t more) {
    for (; m; m = m->up) {
        m->used = m->used - less + more;
        if (m->used > m->peak)
            m->peak = m->used;
    }
}

static void link_block(Mem *m, MemHdr *h) {
    h->prev = &m->head;
    h->next = m->head.next;
    h->next->prev = h;
    m->head.next = h;
}

static void unlink_block(MemHdr *h) {
    h->prev->next = h->next;
    h->next->prev = h->prev;
}

/* Repeatedly growing temporary arrays can put hundreds of system frees in
 * one sweep. Keep their power-of-two element buffers under the same idle
 * budget as small blocks. The array objects themselves are still collected. */
static MemHdr **spare_slot(Mem *m, size_t n, bool array) {
    size_t units = UNITS(sizeof(MemHdr) + n);
    if (units <= MAX_UNITS)
        return &m->spare[units];
#if HXL_ARRAY_POOL
    if (!array || n < 256 || n > (128u << 10) || (n & (n - 1)))
        return NULL;
    size_t i = 0;
    while (n > 256) {
        n >>= 1;
        i++;
    }
    return &m->arrays[i];
#else
    (void)array;
    return NULL;
#endif
}

static MemHdr *take_spare(Mem *m, size_t n, bool array) {
    if (m->idle < n)
        return NULL;
    MemHdr **slot = spare_slot(m, n, array);
    if (!slot || !*slot)
        return NULL;
    MemHdr *h = *slot;
    *slot = h->next;
    m->idle -= system_size(sizeof *h + n);
    return h;
}

static void recycle(Mem *m, MemHdr *h, bool array) {
    MemHdr **slot = spare_slot(m, h->size, array);
    size_t bytes = system_size(sizeof *h + h->size);
    if (slot && bytes <= MEM_IDLE - m->idle) {
        h->next = *slot;
        *slot = h;
        m->idle += bytes;
    } else {
        free(h);
    }
}

/* The heap already links every object and records its size. Only idle blocks need a
 * MemHdr, which fits inside the vacated object. The spare lists take payload sizes. */
void *mem_take_object(Mem *m, size_t *bytes) {
    /* Charge the entire slot, including any space reserved for reuse. */
    size_t n = *bytes;
    if (n <= MAX_UNITS * 16)
        n = system_size(n);
    if (!may_alloc(m, n))
        mem_oom(m);
    MemHdr *h = take_spare(m, n - sizeof *h, false);
    if (!h) {
        h = try_system_block(m, n);
        if (!h)
            mem_oom(m);
    }
    charge(m, 0, n);
    *bytes = n;
    return h;
}

void mem_give_object(Mem *m, void *p, size_t n) {
    MemHdr *h = p;
    charge(m, n, 0);
    h->size = n - sizeof *h;
    recycle(m, h, false);
}

static void *alloc_block(Mem *m, size_t n, bool array) {
    if (n > SIZE_MAX - sizeof(MemHdr) || !may_alloc(m, n + sizeof(MemHdr)))
        mem_oom(m);
    MemHdr *h = take_spare(m, n, array);
    if (!h) {
        h = try_system_block(m, sizeof *h + n);
        if (!h)
            mem_oom(m);
    }
    h->size = n;
    h->scratch = 0;
    link_block(m, h);
    charge(m, 0, n + sizeof *h);
    return h + 1;
}

void *mem_alloc(Mem *m, size_t n) {
    return alloc_block(m, n, false);
}

static void *resize_block(Mem *m, void *p, size_t n, bool array) {
    if (!p)
        return alloc_block(m, n, array);
    MemHdr *h = (MemHdr *)p - 1;
    size_t old = h->size;
    if (n > SIZE_MAX - sizeof *h || (n > old && !may_alloc(m, n - old)))
        mem_oom(m);
    if (n > old)
        drop_idle_for(m, n - old);

    /* The block may move, its neighbours in the ring then have to point to the new place. When it
     * cannot grow nothing has changed yet and the old block stays valid. */
    MemHdr *prev = h->prev, *next = h->next;
    MemHdr *moved = array && n > old ? take_spare(m, n, true) : NULL;
    if (moved) {
        /* Restore both links before recycling the old block. */
        moved->prev = prev;
        moved->next = next;
        moved->scratch = h->scratch;
        memcpy(moved + 1, p, old);
        recycle(m, h, true);
    } else {
        moved = realloc(h, system_size(sizeof *h + n));
        if (!moved)
            mem_oom(m);
    }
    moved->size = n;
    prev->next = moved;
    next->prev = moved;
    charge(m, old, n);
    return moved + 1;
}

void *mem_realloc(Mem *m, void *p, size_t n) {
    return resize_block(m, p, n, false);
}

void *mem_grow_array(Mem *m, void *p, size_t n) {
    return resize_block(m, p, n, HXL_ARRAY_POOL);
}

/* Commit a reload without a second allocation. The parent already accounts for
 * the child, so only the child's own counters change when the block moves. */
void mem_adopt(Mem *child, void *p) {
    MemHdr *h = (MemHdr *)p - 1;
    unlink_block(h);
    link_block(child, h);
    child->used += h->size + sizeof *h;
    if (child->used > child->peak)
        child->peak = child->used;
}

static void release_block(Mem *m, void *p, bool array) {
    if (!p)
        return;
    MemHdr *h = (MemHdr *)p - 1;
    unlink_block(h);
    charge(m, h->size + sizeof *h, 0);
    recycle(m, h, array);
}

void mem_free(Mem *m, void *p) {
    release_block(m, p, false);
}

void mem_free_array(Mem *m, void *p) {
    release_block(m, p, true);
}

void mem_scratch(Mem *m, void *p) {
    ((MemHdr *)p - 1)->scratch = (size_t)m->level + 1;
}

void *mem_temp(Mem *m, size_t n) {
    void *p = mem_alloc(m, n);
    mem_scratch(m, p);
    return p;
}

/* For an operation that was cut off by a longjmp. Outer host calls still run and keep theirs. */
void mem_drop_scratch(Mem *m, int level) {
    for (MemHdr *h = m->head.next; h != &m->head;) {
        MemHdr *next = h->next;
        if (h->scratch > (size_t)level)
            mem_free(m, h + 1);
        h = next;
    }
}

size_t mem_left(const Mem *m) {
    size_t left = SIZE_MAX;
    for (; m; m = m->up) {
        if (!m->limit)
            continue;
        size_t here = m->limit > m->used ? m->limit - m->used : 0;
        if (here < left)
            left = here;
    }
    return left;
}

/* The ring of live blocks runs through m->head, whose address is now another one. */
void mem_moved(Mem *m) {
    if (!m->used)
        m->head.prev = m->head.next = &m->head;
    m->head.next->prev = m->head.prev->next = &m->head;
}

void mem_free_all(Mem *m) {
    drop_idle(m);
    MemHdr *h = m->head.next;
    while (h != &m->head) {
        MemHdr *next = h->next;
        free(h);
        h = next;
    }
    m->head.prev = m->head.next = &m->head;
    charge(m->up, m->used, 0);
    m->used = 0;
}

size_t mem_mul(Mem *m, size_t a, size_t b) {
    if (a != 0 && b > SIZE_MAX / a)
        mem_oom(m);
    return a * b;
}

/* ---- arena ---- */

/* Rounds up. Callers have ruled out values close to SIZE_MAX. */
#define ALIGN16(n) (((n) + 15u) & ~(size_t)15u)
#define BLOCK_HDR ALIGN16(sizeof(ArenaBlock))

void arena_init(Arena *a, Mem *m) {
    a->mem = m;
    a->top = NULL;
}

void arena_free(Arena *a) {
    for (ArenaBlock *b = a->top; b;) {
        ArenaBlock *next = b->next;
        mem_free(a->mem, b);
        b = next;
    }
    a->top = NULL;
}

/* Puts a new block with room for n bytes on top. Blocks double from 2 KiB up to 1 MiB. */
static ArenaBlock *add_block(Arena *a, size_t n) {
    /* Fit the entire allocation, including the two headers, into the
     * size class. An extra header can otherwise cost a whole page. */
    const size_t overhead = BLOCK_HDR + ALIGN16(sizeof(MemHdr));
    const size_t limit = 1u << 20;
    ArenaBlock *last = a->top;
    size_t bytes = 2048;
    if (last)
        bytes = last->cap >= limit / 2 - overhead ? limit : 2 * (last->cap + overhead);
    size_t cap = bytes - overhead;
    if (cap < n)
        cap = n;

    ArenaBlock *block = mem_alloc(a->mem, BLOCK_HDR + cap);
    block->cap = cap;
    block->used = 0;
    block->next = last;
    a->top = block;
    return block;
}

void *arena_alloc(Arena *a, size_t n) {
    if (n > SIZE_MAX / 2)
        mem_oom(a->mem);
    n = ALIGN16(n ? n : 1);
    ArenaBlock *b = a->top;
    if (!b || b->cap - b->used < n)
        b = add_block(a, n);
    char *p = (char *)b + BLOCK_HDR + b->used;
    b->used += n;

    /* Most requests are small. Clearing a fixed size needs no call, so each range of sizes clears
     * its first and its last bytes; the two overlap in the middle. */
    if (n > 256)
        return memset(p, 0, n);
    if (n > 128) {
        memset(p, 0, 128);
        memset(p + n - 128, 0, 128);
    } else if (n > 64) {
        memset(p, 0, 64);
        memset(p + n - 64, 0, 64);
    } else if (n > 32) {
        memset(p, 0, 32);
        memset(p + n - 32, 0, 32);
    } else {
        memset(p, 0, 16);
        memset(p + n - 16, 0, 16);
    }
    return p;
}

char *arena_strndup(Arena *a, const char *s, size_t n) {
    char *p = arena_alloc(a, n + 1); /* zeroed, which also terminates the copy */
    if (n)
        memcpy(p, s, n);
    return p;
}

void *vec_grow(Arena *a, void *old, int n, int *cap, size_t elem) {
    if (*cap > INT_MAX / 2)
        mem_oom(a->mem);
    int new_cap = *cap ? *cap * 2 : 4;
    void *p = arena_alloc(a, mem_mul(a->mem, (size_t)new_cap, elem));
    if (n)
        memcpy(p, old, (size_t)n * elem);
    *cap = new_cap;
    return p;
}

/* ---- buffers ---- */

void buf_init(Buf *b, Mem *m) {
    b->mem = m;
    b->s = NULL;
    b->n = b->cap = 0;
}

void buf_free(Buf *b) {
    mem_free(b->mem, b->s);
    b->s = NULL;
    b->n = b->cap = 0;
}

/* Makes room for extra bytes and a terminator behind them. */
static void buf_need(Buf *b, size_t extra) {
    if (extra > SIZE_MAX / 2 - b->n)
        mem_oom(b->mem);
    size_t need = b->n + extra + 1;
    if (need <= b->cap)
        return;
    size_t cap = b->cap ? b->cap : 32;
    while (cap < need)
        cap *= 2;
    b->s = mem_realloc(b->mem, b->s, cap);
    mem_scratch(b->mem, b->s);
    b->cap = cap;
}

void buf_put(Buf *b, const char *s, size_t n) {
    if (!n)
        return;
    buf_need(b, n);
    memcpy(b->s + b->n, s, n);
    b->n += n;
}

void buf_puts(Buf *b, const char *s) {
    buf_put(b, s, strlen(s));
}

void buf_putc(Buf *b, char c) {
    buf_put(b, &c, 1);
}

void buf_vprintf(Buf *b, const char *fmt, va_list ap) {
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (n <= 0)
        return;
    buf_need(b, (size_t)n);
    vsnprintf(b->s + b->n, (size_t)n + 1, fmt, ap);
    b->n += (size_t)n;
}

void buf_printf(Buf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    buf_vprintf(b, fmt, ap);
    va_end(ap);
}

void buf_utf8(Buf *b, uint32_t cp) {
    char bytes[4];
    int n = utf8_encode(cp, bytes);
    buf_put(b, bytes, (size_t)n);
}

const char *buf_cstr(Buf *b) {
    buf_need(b, 0);
    b->s[b->n] = 0;
    return b->s;
}

/* ---- ordering hash: 32-bit murmur mixing, reduced to 30 bits ---- */

static uint32_t rotl(uint32_t x, int r) {
    return (x << r) | (x >> (32 - r));
}

uint32_t order_mix_word(uint32_t h, uint32_t word) {
    word *= 0xcc9e2d51u;
    word = rotl(word, 15);
    word *= 0x1b873593u;
    h ^= word;
    h = rotl(h, 13);
    return h * 5 + 0xe6546b64u;
}

int32_t order_finish(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return (int32_t)(h & 0x3fffffffu);
}

uint32_t order_mix_text(uint32_t h, const char *s, size_t n) {
    size_t len = n, i = 0;
    const unsigned char *p = (const unsigned char *)s;
    if (len > 255)
        len = 255; /* long inputs: only a prefix takes part */
    for (; i + 4 <= len; i += 4)
        h = order_mix_word(h, (uint32_t)p[i] | (uint32_t)p[i + 1] << 8 | (uint32_t)p[i + 2] << 16 |
                                  (uint32_t)p[i + 3] << 24);
    uint32_t rest = 0; /* the last one to three bytes */
    switch (len & 3) {
    case 3:
        rest |= (uint32_t)p[i + 2] << 16;
        /* fall through */
    case 2:
        rest |= (uint32_t)p[i + 1] << 8;
        /* fall through */
    case 1:
        rest |= p[i];
        h = order_mix_word(h, rest);
        break;
    default:
        break;
    }
    h ^= (uint32_t)n;
    return h;
}

int32_t order_hash_str(const char *s, size_t n) {
    return order_finish(order_mix_text(0, s, n));
}

int32_t order_hash_int(int64_t v) {
    v = v * 2 + 1; /* the shape integers have in the reference tables */
    uint32_t n = (uint32_t)((uint64_t)(v >> 32) ^ (uint64_t)(v >> 63) ^ (uint64_t)v);
    return order_finish(order_mix_word(0, n));
}

/* ---- atoms ---- */

void atoms_init(AtomTable *t, Mem *m) {
    arena_init(&t->arena, m);
    t->count = 0;
    t->mask = 511;
    t->slots = NULL;
    t->slots = mem_alloc(m, (t->mask + 1u) * sizeof *t->slots);
    memset(t->slots, 0, (t->mask + 1u) * sizeof *t->slots);
}

#ifndef HXL_SINGLE_FILE
void atoms_free(AtomTable *t) {
    mem_free(t->arena.mem, t->slots);
    t->slots = NULL;
    arena_free(&t->arena);
}
#endif

static uint32_t fnv_append(uint32_t h, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}

static uint32_t fnv(const char *s, size_t n) {
    return fnv_append(2166136261u, s, n);
}

/* Match a compound identifier without allocating or truncating a temporary string. */
Atom *atom_find_prefixed(const AtomTable *t, const char *prefix, const char *s) {
    size_t p = strlen(prefix), n = strlen(s);
    uint32_t h = fnv_append(fnv(prefix, p), s, n);
    for (Atom *a = t->slots[h & t->mask]; a; a = a->next) {
        if (a->hash == h && a->len >= p && a->len - p == n && !memcmp(a->s, prefix, p) &&
            !memcmp(a->s + p, s, n))
            return a;
    }
    return NULL;
}

/* The atom with this text and hash h, or NULL. */
static Atom *lookup_atom(const AtomTable *t, uint32_t h, const char *s, size_t n) {
    for (Atom *a = t->slots[h & t->mask]; a; a = a->next) {
        if (a->hash == h && a->len == n && memcmp(a->s, s, n) == 0)
            return a;
    }
    return NULL;
}

Atom *atom_find(const AtomTable *t, const char *s) {
    size_t n = strlen(s);
    return lookup_atom(t, fnv(s, n), s, n);
}

/* Doubles the slots. Atoms stay where they are, only their chains are made anew. */
static void grow_slots(AtomTable *t) {
    uint32_t mask = t->mask * 2 + 1;
    Atom **slots = mem_alloc(t->arena.mem, (mask + (size_t)1) * sizeof *slots);
    memset(slots, 0, (mask + (size_t)1) * sizeof *slots);
    for (uint32_t i = 0; i <= t->mask; i++) {
        for (Atom *a = t->slots[i]; a;) {
            Atom *next = a->next;
            a->next = slots[a->hash & mask];
            slots[a->hash & mask] = a;
            a = next;
        }
    }
    mem_free(t->arena.mem, t->slots);
    t->slots = slots;
    t->mask = mask;
}

/* The order in which fields are listed: the lowest 30 bits of their hash, read in reverse. */
static int32_t field_order_key(const char *s, size_t n) {
    uint32_t hash = (uint32_t)order_hash_str(s, n), reversed = 0;
    for (int i = 0; i < 30; i++)
        reversed = reversed << 1 | (hash >> i & 1);
    return (int32_t)reversed;
}

/* Finds the atom or makes it. The table stays valid when memory runs out on the way. */
Atom *atom_n(AtomTable *t, const char *s, size_t n) {
    uint32_t h = fnv(s, n);
    Atom *known = lookup_atom(t, h, s, n);
    if (known)
        return known;
    if (n > UINT32_MAX / 2)
        mem_oom(t->arena.mem);
    if (t->count > t->mask)
        grow_slots(t);

    Atom *a = arena_alloc(&t->arena, sizeof *a + n + 1);
    a->len = (uint32_t)n;
    a->hash = h;
    a->order = field_order_key(s, n);
    memcpy(a->s, s, n);
    a->next = t->slots[h & t->mask];
    t->slots[h & t->mask] = a;
    t->count++;
    return a;
}

Atom *atom(AtomTable *t, const char *s) {
    return atom_n(t, s, strlen(s));
}

/* ---- UTF-8 ---- */

/* Length of the sequence that starts with this byte, 0 when none can. 0xc0 and 0xc1 could only
 * start longer spellings of ASCII. */
static int sequence_length(uint32_t first) {
    if (first < 0x80)
        return 1;
    if (first >= 0xf0 && first < 0xf8)
        return 4;
    if (first >= 0xe0 && first < 0xf0)
        return 3;
    if (first >= 0xc2 && first < 0xe0)
        return 2;
    return 0;
}

/* A byte that is no valid UTF-8 counts as one character, U+FFFD. Surrogates are let through. */
int utf8_decode(const char *s, size_t n, uint32_t *cp) {
    const unsigned char *p = (const unsigned char *)s;
    if (n == 0) {
        *cp = 0;
        return 0;
    }
    uint32_t c = p[0];
    int len = sequence_length(c);
    if (len == 1) {
        *cp = c;
        return 1;
    }
    if (len == 0 || (size_t)len > n) {
        *cp = 0xfffd;
        return 1;
    }
    c &= 0x7fu >> len;
    for (int i = 1; i < len; i++) {
        if ((p[i] & 0xc0) != 0x80) {
            *cp = 0xfffd;
            return 1;
        }
        c = c << 6 | (p[i] & 0x3fu);
    }
    /* longer than needed, or past the last code point */
    if ((len == 3 && c < 0x800) || (len == 4 && (c < 0x10000 || c > 0x10ffff))) {
        *cp = 0xfffd;
        return 1;
    }
    *cp = c;
    return len;
}

int utf8_encode(uint32_t cp, char out[4]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | (cp >> 18 & 7));
    out[1] = (char)(0x80 | (cp >> 12 & 0x3f));
    out[2] = (char)(0x80 | (cp >> 6 & 0x3f));
    out[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}

/* Validation already knows the width of each character. Count the extra bytes
 * so a caller importing a string need not scan the copy a second time. */
bool utf8_validate(const char *s, size_t n, size_t *chars) {
    size_t i = 0, extra = 0;
    while (i < n) {
        if ((unsigned char)s[i] < 0x80) {
            if (n - i >= sizeof(uint64_t)) {
                uint64_t word;
                memcpy(&word, s + i, sizeof word);
                if (!(word & UINT64_C(0x8080808080808080))) {
                    i += sizeof word;
                    continue;
                }
            }
            i++;
            continue;
        }
        uint32_t cp;
        int used = utf8_decode(s + i, n - i, &cp);
        if (used == 1) /* only a mistake takes one byte here */
            return false;
        i += (size_t)used;
        extra += (size_t)used - 1;
    }
    if (chars)
        *chars = n - extra;
    return true;
}

size_t utf8_count(const char *s, size_t n) {
    size_t count = 0, i = 0;
    while (i < n) {
        if ((unsigned char)s[i] < 0x80) {
            i++;
            count++;
            continue;
        }
        uint32_t cp;
        i += (size_t)utf8_decode(s + i, n - i, &cp);
        count++;
    }
    return count;
}

/* ---- sources ---- */

/* Copies path and text into the arena and finds the lines. "\n", "\r\n" and "\r" end a line. */
SrcFile *src_new(Arena *a, const char *path, const char *text, size_t len) {
    if (len > INT_MAX - 16)
        mem_oom(a->mem);
    SrcFile *f = ANEW(a, SrcFile);
    f->path = arena_strndup(a, path, strlen(path));
    f->text = arena_strndup(a, text, len);
    f->len = len;

    /* count first, the table then has its final size */
    int n = 1, lf = 0, cr = 0;
    unsigned char all = 0; /* every byte joined: the top bit tells whether there is any non-ASCII */
    for (size_t i = 0; i < len; i++) {
        all |= (unsigned char)text[i];
        lf += text[i] == '\n';
        cr += text[i] == '\r';
    }
    f->chars = f->lines = arena_alloc(a, ((size_t)lf + (size_t)cr + 1) * sizeof *f->lines);
    if (!cr) {
        const char *q = text;
        for (; n <= lf; n++) {
            q = (const char *)memchr(q, '\n', len - (size_t)(q - text)) + 1;
            f->lines[n] = (int)(q - text);
        }
    } else {
        for (size_t i = 0; i < len; i++) {
            bool before_lf = i + 1 < len && text[i + 1] == '\n';
            if (text[i] == '\n' || (text[i] == '\r' && !before_lf))
                f->lines[n++] = (int)i + 1;
        }
    }
    f->nlines = n;

    if (all & 0x80) {
        f->chars = arena_alloc(a, (size_t)n * sizeof *f->chars);
        for (int i = 1; i < n; i++) {
            const int start = f->lines[i - 1];
            const int count = (int)utf8_count(text + start, (size_t)(f->lines[i] - start));
            f->chars[i] = f->chars[i - 1] + count;
        }
    }
    return f;
}

/* The last line that starts at or before the offset. */
static int line_index(const SrcFile *f, int off) {
    int lo = 0, hi = f->nlines - 1;
    while (lo < hi) {
        int mid = lo + (hi - lo + 1) / 2;
        if (f->lines[mid] <= off)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

int src_chars(const SrcFile *f, int off) {
    if (f->chars == f->lines)
        return off;
    int i = line_index(f, off); /* no character crosses the start of a line */
    return f->chars[i] + (int)utf8_count(f->text + f->lines[i], (size_t)(off - f->lines[i]));
}

int src_line(const SrcFile *f, int off) {
    const int line = line_index(f, off);
    for (int i = f->marks.n - 1; i >= 0; i--) {
        const LineMark *mark = &f->marks.v[i];
        if (mark->line <= line)
            return (int)((unsigned)mark->shown + (unsigned)(line - mark->line));
    }
    return line + 1;
}

int src_line_start(const SrcFile *f, int off) {
    return f->lines[line_index(f, off)];
}

/* The lexer may read a directive more than once. */
void src_mark_line(Arena *a, SrcFile *f, int off, int shown) {
    const LineMark mark = {line_index(f, off) + 1, shown};
    if (!f->marks.n || f->marks.v[f->marks.n - 1].line < mark.line)
        VPUSH(a, &f->marks, mark);
}

int src_col(const SrcFile *f, int off) {
    int start = src_line_start(f, off);
    if (off > (int)f->len)
        off = (int)f->len;
    if (off < start)
        off = start;
    return (int)utf8_count(f->text + start, (size_t)(off - start)) + 1;
}

/* Both ranges and what lies between. Only the first one when they are in different files. */
Pos pos_union(Pos a, Pos b) {
    if (!a.f)
        return b;
    if (!b.f || a.f != b.f)
        return a;
    Pos r = {a.f, a.lo < b.lo ? a.lo : b.lo, a.hi > b.hi ? a.hi : b.hi};
    return r;
}

/* ---- numbers ---- */

/* Reads [+-] digits [. digits] [e [+-] digits] with at least one digit before the exponent.
 * *used receives the bytes that belong to the number, 0 when there is none.
 *
 * The longest valid prefix is copied for strtod, which then sees no hexadecimal forms and finds
 * the decimal point its locale wants. */
double hx_strtod(Mem *m, const char *s, size_t n, size_t *used) {
    const char *point = localeconv()->decimal_point;
    const size_t point_len = strlen(point);
    char small[80], *copy = small;
    if (n + point_len + 1 > sizeof small)
        copy = mem_alloc(m, n + point_len + 1);

    size_t i = 0, out = 0, digits = 0;
    if (i < n && (s[i] == '-' || s[i] == '+'))
        copy[out++] = s[i++];
    while (i < n && s[i] >= '0' && s[i] <= '9') {
        copy[out++] = s[i++];
        digits++;
    }
    if (i < n && s[i] == '.') {
        memcpy(copy + out, point, point_len);
        out += point_len;
        i++;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            copy[out++] = s[i++];
            digits++;
        }
    }
    if (digits == 0) {
        if (used)
            *used = 0;
        if (copy != small)
            mem_free(m, copy);
        return 0;
    }

    /* an "e" without digits behind it does not belong to the number */
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        size_t end = i + 1;
        if (end < n && (s[end] == '-' || s[end] == '+'))
            end++;
        if (end < n && s[end] >= '0' && s[end] <= '9') {
            while (end < n && s[end] >= '0' && s[end] <= '9')
                end++;
            memcpy(copy + out, s + i, end - i);
            out += end - i;
            i = end;
        }
    }

    copy[out] = 0;
    double d = strtod(copy, NULL);
    if (copy != small)
        mem_free(m, copy);
    if (used)
        *used = i;
    return d;
}

void hx_digits(double d, int precision, char out[48]) {
    snprintf(out, 48, "%.*g", precision, d);
    const char *point = localeconv()->decimal_point;
    if (!strcmp(point, "."))
        return;
    char *at = strstr(out, point);
    if (!at)
        return;
    /* the point of the locale may be longer than one byte */
    *at = '.';
    memmove(at + 1, at + strlen(point), strlen(at + strlen(point)) + 1);
}

void hx_fmt_float(double d, char out[48]) {
    if (isnan(d)) {
        strcpy(out, "nan");
        return;
    }
    if (isinf(d)) {
        strcpy(out, d > 0 ? "infinity" : "neg_infinity");
        return;
    }
    /* the shortest of three precisions that reads back as the same number; too short to need
     * memory for that */
    hx_digits(d, 12, out);
    if (hx_strtod(NULL, out, strlen(out), NULL) != d)
        hx_digits(d, 15, out);
    if (hx_strtod(NULL, out, strlen(out), NULL) != d)
        hx_digits(d, 18, out);
}

/* Math.floor and friends reduce large results differently from Std.int. */
int32_t hx_round_i(double d) {
    return isfinite(d) ? (int32_t)fmod(d, 2147483648.0) : 0;
}

/* Truncation to 64 bits saturates, then the low half is kept: 0 for the smallest 64-bit integer
 * and everything below, -1 for what is too large. */
int32_t hx_f2i(double d) {
    if (isnan(d) || d <= -9223372036854775808.0)
        return 0;
    if (d >= 9223372036854775808.0)
        return -1;
    double t = trunc(d);
    if (t >= -2147483648.0 && t <= 2147483647.0)
        return (int32_t)t;
    double low = fmod(t, 4294967296.0);
    if (low < 0)
        low += 4294967296.0;
    uint32_t bits = (uint32_t)low;
    int32_t r;
    memcpy(&r, &bits, sizeof r);
    return r;
}

/* ---- diagnostics ---- */

_Noreturn void hx_rethrow(Core *c) {
    ErrFrame *f = c->err;
    if (!f) {
        fputs("hxl: diagnostic outside a protected region\n", stderr);
        exit(70);
    }
    c->diag.set = true;
    mem_longjmp(f->jb);
}

char *hx_sprintf(Core *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    char *s = arena_alloc(&c->arena, (size_t)(n < 0 ? 0 : n) + 1);
    if (n > 0)
        vsnprintf(s, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return s;
}

char *hx_join(Core *c, const char *a, const char *b, const char *d) {
    size_t na = strlen(a), nb = strlen(b), nd = strlen(d);
    char *s = arena_alloc(&c->arena, na + nb + nd + 1);
    memcpy(s, a, na);
    memcpy(s + na, b, nb);
    memcpy(s + na + nb, d, nd);
    return s;
}

/* Whether "For function argument 'x'" is added to an error inside an argument. Haxe leaves it out
 * where the error is reported before the call can add anything, and where the text has it. */
static bool names_argument(const Core *c, const char *code, const char *msg) {
    if (!strcmp(code, ERR_TYPE_NOT_FOUND) || !strncmp(msg, "error: ", 7) ||
        strstr(msg, "unction argument '"))
        return false;
    if (!strcmp(code, ERR_CALL_ARITY))
        return strstr(msg, "callback") != NULL;
    const bool pattern_variables = strstr(msg, "pattern variables must be") != NULL;
    if (c->caught) {
        /* an unknown name ends the call as it is */
        return c->arg_shown || strcmp(code, ERR_NAME_UNKNOWN) || pattern_variables;
    }
    return strcmp(code, ERR_PRIVATE_ACCESS) && strcmp(code, ERR_FIELD_NOT_FOUND) &&
           strcmp(code, ERR_LOOP_CONTROL) && !pattern_variables &&
           strcmp(msg, MSG_VOID_AS_VALUE);
}

static void describe(Core *c, const char *code, Pos p, const char *fmt, va_list ap) {
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    c->diag.msg = arena_alloc(&c->arena, (size_t)(n < 0 ? 0 : n) + 1);
    if (n > 0)
        vsnprintf(c->diag.msg, (size_t)n + 1, fmt, ap);

    if (c->arg && names_argument(c, code, c->diag.msg))
        c->diag.msg = (char *)hx_sprintf(c, "%s\nFor %sfunction argument '%s'", c->diag.msg,
                                         c->arg_opt ? "optional " : "", c->arg);
    c->arg = NULL;

    snprintf(c->diag.code, sizeof c->diag.code, "%s", code);
    c->diag.pos = p;
    c->diag.next = NULL;
    c->diag.follows = false;
    c->diag.set = true;
}

void hx_describe(Core *c, const char *code, Pos p, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    describe(c, code, p, fmt, ap);
    va_end(ap);
}

_Noreturn void hx_fail(Core *c, const char *code, Pos p, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    describe(c, code, p, fmt, ap);
    va_end(ap);
    hx_rethrow(c);
}

void hx_enter(Core *c, Pos p) {
    if (++c->depth > 600)
        hx_fail(c, ERR_LIMIT, p, "Program is nested too deeply");
}

/* ---- suggestions for misspelled names ---- */

enum { MAX_SUGGESTED = 60 }; /* longer names, in bytes, are neither compared nor suggested */

/* Letters to insert, remove or replace on the way from a to b, each at most MAX_SUGGESTED long. */
static int edit_distance(const char *a, int len_a, const char *b, int len_b) {
    int row[MAX_SUGGESTED + 1]; /* distances of the first i letters of a to every start of b */
    for (int j = 0; j <= len_b; j++)
        row[j] = j;
    for (int i = 1; i <= len_a; i++) {
        int diagonal = row[0];
        row[0] = i;
        for (int j = 1; j <= len_b; j++) {
            int above = row[j];
            int best = diagonal + (a[i - 1] != b[j - 1]);
            if (above + 1 < best)
                best = above + 1;
            if (row[j - 1] + 1 < best)
                best = row[j - 1] + 1;
            row[j] = best;
            diagonal = above;
        }
    }
    return row[len_b];
}

/* The names closest to want, the best ones first. At most a third of the letters may differ. */
const char *hx_similar(Core *c, const char *want, Atom **names, int n, const char *lead,
                       int *count) {
    int want_len = (int)strlen(want), found = 0;
    int *cost = arena_alloc(&c->arena, sizeof *cost * (size_t)(n + 1)); /* -1: not similar */
    for (int i = 0; i < n; i++) {
        const char *name = names[i]->s;
        int len = (int)strlen(name);
        cost[i] = -1;
        if (len > MAX_SUGGESTED || want_len > MAX_SUGGESTED)
            continue;
        int distance = edit_distance(want, want_len, name, len);
        if (distance > (len < want_len ? len : want_len) / 3)
            continue;
        cost[i] = distance;
        found++;
    }
    *count = found;

    const char *list = "";
    for (int distance = 0; distance <= want_len; distance++) {
        for (int i = 0; i < n; i++) {
            if (cost[i] == distance)
                list = hx_sprintf(c, "%s%s%s%s", list, *list ? ", " : "", lead, names[i]->s);
        }
    }
    return list;
}

const char *hx_suggest(Core *c, const char *want, Atom **names, int n) {
    int found;
    const char *list = hx_similar(c, want, names, n, "", &found);
    if (!found)
        return "";
    return hx_sprintf(c, " (Suggestion%s: %s)", found > 1 ? "s" : "", list);
}
