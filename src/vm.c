/* Virtual machine: heap, collector, value operations and the interpreter loop.
 *
 * Sections: heap (objects, collector), strings, arrays objects and classes, value operations,
 * printing, exceptions, fields, the register stack, calls, arithmetic slow paths, unwinding and
 * traces, the interpreter loop, start and end.
 *
 * Two ways lead out of a function here. An exception of the program is an ordinary result: the
 * function returns false with the value in vm->exc. Running out of memory is a longjmp to
 * vm->mem.oom, so no function may rely on code behind an allocation to clean up; what has to go is
 * freed by whoever set the jump (guarded_call in host.c), with the help of mem_scratch and the
 * saved counters. */
#include "vm.h"
#include "macro.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Values nested deeper than this are printed as <...>. */
#define MAX_PRINT 5

/* ---- heap ---- */

/* Keep the first allocation interval short for small, short-lived heaps.
 * Larger heaps still get as much headroom as the last collection retained. */
#define GC_HEADROOM (1u << 20)

/* Only the first `clear` bytes are zeroed. Never collects: a new object that nothing refers to yet
 * is safe until the next safe point. Small objects without space for an idle list header and
 * objects too large for Obj.size retain the ordinary allocation header. */
static inline Obj *alloc_object(VM *vm, size_t n, size_t clear, int kind) {
    bool own = n >= sizeof(MemHdr) && n <= UINT32_MAX;
    Obj *o = own ? mem_take_object(&vm->mem, &n) : mem_alloc(&vm->mem, n);
    memset(o, 0, clear);
    o->size = own ? (uint32_t)n : 0;
    o->kind = (uint8_t)kind;
    o->next = vm->heap;
    vm->heap = o;
    vm->bytes += n + (own ? 0 : sizeof(MemHdr));
    return o;
}

Obj *vm_alloc(VM *vm, size_t n, int kind) {
    return alloc_object(vm, n, n, kind);
}

/* Lets the host release its pointer. The heap is half swept or on its way out at this time, so
 * while `dropping` is set every call of the host into this VM is refused (vm_closed). The
 * refusal leaves a message in diag, which is taken back: the operation under way outside must
 * not notice. */
static void drop_native(VM *vm, NativeO *o) {
    if (!o->drop)
        return;
    const char *diag = vm->diag;
    vm->dropping = true;
    o->drop(o->ud, o->p);
    vm->dropping = false;
    vm->diag = diag;
}

static void free_object(VM *vm, Obj *o) {
    switch (o->kind) {
    case O_ARR: {
        Arr *a = (Arr *)o;
        if (a->v != a->initial)
            mem_free_array(&vm->mem, a->v);
        break;
    }
    case O_ANON:
        mem_free(&vm->mem, ((AnonO *)o)->k);
        mem_free(&vm->mem, ((AnonO *)o)->v);
        break;
    case O_MAP:
        mem_free(&vm->mem, ((MapO *)o)->e);
        mem_free(&vm->mem, ((MapO *)o)->bucket);
        break;
    case O_BUF:
        mem_free(&vm->mem, ((BufO *)o)->s);
        break;
    case O_BYTES:
        mem_free(&vm->mem, ((BytesO *)o)->b);
        break;
    case O_NATIVE:
        drop_native(vm, (NativeO *)o);
        break;
    case O_PROCESS:
        os_close_process(o);
        break;
    case O_NATIVE_STRING:
    case O_STR:
        if (vm->str_at == (Str *)o)
            vm->str_at = NULL;
        break;
    default:
        break;
    }
    if (o->size)
        mem_give_object(&vm->mem, o, o->size);
    else
        mem_free(&vm->mem, o);
}

/* ---- the collector ----
 *
 * Mark and sweep; objects never move. An object is white (mark 0), or marked and gray while it
 * waits in the list below, or marked and done. Collecting has to work when memory is short, so the
 * list may fail to grow: `lost` then says that some marked object was not listed, and the heap is
 * searched for marked objects again. For the same reason the list comes from realloc and not from
 * vm->mem, whose failure would leave by longjmp in the middle of a collection. */

typedef struct Gray {
    Obj **v;
    size_t n, cap;
    bool lost;
} Gray;

/* Marks a value, and lists it when it refers to others. */
static void shade(VM *vm, Gray *g, Value v) {
    if (v.t != V_OBJ || v.u.o->mark)
        return;
    Obj *o = v.u.o;
    o->mark = 1;
    if (o->kind == O_STR || o->kind == O_NATIVE_STRING || o->kind == O_BUF ||
        o->kind == O_BYTES || o->kind == O_NATIVE || o->kind == O_PROCESS)
        return;
    if (g->n == g->cap) {
        size_t cap = g->cap ? g->cap * 2 : 256;
        Obj **grown = vm->mem.fail_after == 0 ? NULL : realloc(g->v, cap * sizeof *grown);
        if (!grown) {
            g->lost = true;
            return;
        }
        g->v = grown;
        g->cap = cap;
    }
    g->v[g->n++] = o;
}

/* Shades everything the object refers to. */
static void visit_children(VM *vm, Gray *g, Obj *o) {
    switch (o->kind) {
    case O_ARR: {
        const Arr *a = (Arr *)o;
        if (arr_tag(a))
            break;
        for (int i = 0; i < a->n; i++)
            shade(vm, g, a->v[i]);
        break;
    }
    case O_ANON: {
        const AnonO *a = (AnonO *)o;
        for (int i = 0; i < a->n; i++)
            shade(vm, g, a->v[i]);
        break;
    }
    case O_INST: {
        const Inst *inst = (Inst *)o;
        for (int i = 0; i < inst->cls->nfields; i++)
            shade(vm, g, inst->f[i]);
        break;
    }
    case O_ENUM: {
        const EnumV *e = (EnumV *)o;
        for (int i = 0; i < e->n; i++)
            shade(vm, g, e->a[i]);
        break;
    }
    case O_FUNC: {
        const FuncO *f = (FuncO *)o;
        shade(vm, g, f->self);
        for (int i = 0; i < f->ncap; i++)
            shade(vm, g, f->cap[i]);
        break;
    }
    case O_CELL:
        shade(vm, g, ((Cell *)o)->v);
        break;
    case O_MAP: {
        const MapO *m = (MapO *)o;
        for (int i = 0; i < m->used; i++) {
            if (m->e[i].next != MAP_HOLE) {
                shade(vm, g, m->e[i].k);
                shade(vm, g, m->e[i].v);
            }
        }
        break;
    }
    case O_REGEX: /* two values follow the header */
        for (int i = 0; i < 2; i++)
            shade(vm, g, ((Value *)(o + 1))[i]);
        break;
    case O_HANDLE:
        if (((Handle *)o)->def)
            shade(vm, g, OBJV(((Handle *)o)->def));
        break;
    case O_CLASS:
        if (((Class *)o)->meta)
            shade(vm, g, OBJV(((Class *)o)->meta));
        break;
    default:
        break;
    }
}

/* Marks the registers of one thread, whose top block is b, and forgets the dead ones.
 *
 * A callee reuses the caller's registers from the argument window on. Within a block it simply runs
 * over them. Across a block boundary they were copied, so the old copies are dead: of the previous
 * block only the prefix before that window is live.
 *
 * A suspended frame may reach beyond that live prefix. Its registers there are never read before
 * they are written again, but `safe` promises that they name no dead object, so they are cleared
 * here. What lies behind the furthest frame leaves the safe prefix and is cleared when it is next
 * used. */
static void mark_stack(VM *vm, Gray *g, StackBlock *b, const Frame *frames, int count) {
    int live = count ? frames[count - 1].base + frames[count - 1].p->nregs : 0;
    while (b) {
        int end = live;
        for (int i = b->first; i < count; i++) {
            const Frame *f = &frames[i];
            if (f->base + f->p->nregs > end)
                end = f->base + f->p->nregs;
            if (f->fn)
                shade(vm, g, OBJV(f->fn));
        }
        for (int i = 0; i < live; i++)
            shade(vm, g, b->slots[i]);
        for (int i = live; i < end; i++)
            b->slots[i] = NULLV;
        b->safe = end;
        count = b->first;
        if (!b->prev)
            break;
        live = b->origin - b->prev->origin;
        b = b->prev;
    }
}

/* Every place outside the heap that may name an object. A new field of HxlVM, Program or Thread
 * that holds a Value belongs here. */
static void mark_roots(VM *vm, Gray *g) {
    Program *p = &vm->pr;
    /* Cached blocks have no roots. Their initialized slots remain reusable only until collection
     * can reclaim objects referenced by those slots. */
    for (StackBlock *b = vm->spare_blocks; b; b = b->prev)
        b->safe = 0;
    mark_stack(vm, g, vm->stack, vm->frames, vm->nframes);
    for (Thread *t = vm->threads; t; t = t->next) {
        shade(vm, g, t->obj);
        shade(vm, g, t->body);
        if (t == vm->cur) /* its stack is the one above, what the thread has saved is stale */
            continue;
        shade(vm, g, t->exc);
        mark_stack(vm, g, t->stack, t->frames, t->nframes);
    }
    for (int i = 0; i < p->nglobals; i++)
        shade(vm, g, p->globals[i]);
    for (int i = 0; i < p->consts.n; i++)
        shade(vm, g, p->consts.v[i]);
    for (int i = 0; i < vm->nswaps; i++)
        shade(vm, g, vm->swaps[i]);
    for (int i = 0; i < p->ctors.n; i++)
        shade(vm, g, p->ctors.v[i]->single);
    /* also constructors that only reflection has reached */
    for (int i = 0; i < p->classes.n; i++) {
        const Class *cls = p->classes.v[i];
        for (int k = 0; k < cls->nctors; k++)
            shade(vm, g, cls->ctors[k]->single);
    }
    for (int i = 0; i < p->classes.n; i++) {
        if (p->classes.v[i]->meta)
            shade(vm, g, OBJV(p->classes.v[i]->meta));
    }
    for (int i = 0; i < vm->ntemps; i++)
        shade(vm, g, vm->temps[i]);
    for (uint32_t i = 0; i < vm->nrefs; i++) {
        if (vm->refs[i].live)
            shade(vm, g, vm->refs[i].v);
    }
    shade(vm, g, vm->exc);
    shade(vm, g, vm->host_ref);
    if (vm->has_failed)
        shade(vm, g, vm->failed);
    if (vm->has_thrown)
        shade(vm, g, vm->thrown);
}

/* Visits listed objects until nothing marked is left unvisited, see Gray.lost. */
static void drain_gray(VM *vm, Gray *g) {
    for (;;) {
        while (g->n)
            visit_children(vm, g, g->v[--g->n]);
        if (!g->lost)
            break;
        g->lost = false;
        for (Obj *o = vm->heap; o; o = o->next) {
            if (!o->mark)
                continue;
            visit_children(vm, g, o);
            while (g->n)
                visit_children(vm, g, g->v[--g->n]);
        }
    }
}

/* Frees what is not marked and takes the marks off the rest. */
static void sweep(VM *vm) {
    Obj **link = &vm->heap;
    while (*link) {
        Obj *o = *link;
        if (o->mark || o->perm) {
            o->mark = 0;
            link = &o->next;
            continue;
        }
        *link = o->next;
        /* a name keeps its string only as long as somebody else does */
        if (o->kind == O_STR && ((Str *)o)->atom && ((Str *)o)->atom->rt == o)
            ((Str *)o)->atom->rt = NULL;
        free_object(vm, o);
    }
    /* permanent descriptors live outside the heap list */
    for (int i = 0; i < vm->pr.classes.n; i++)
        vm->pr.classes.v[i]->h.mark = 0;
}

/* Allocates nothing from vm->mem. May run the drop functions of the host. */
void vm_gc(VM *vm) {
    Gray g = {0};
    mark_roots(vm, &g);
    drain_gray(vm, &g);
    free(g.v);
    sweep(vm);
    vm->bytes = vm->mem.used;
    /* as much again as there are objects; the stack is not one of them */
    size_t objects = vm->bytes - vm->stack_bytes;
    vm->next_gc = vm->bytes + (objects > GC_HEADROOM ? objects : GC_HEADROOM);
    vm_pace(vm);
    vm->gcs++;
}

/* Garbage must not use up the budget; close to it collections come sooner. */
void vm_pace(VM *vm) {
    size_t left = mem_left(&vm->mem);
    if (left == SIZE_MAX)
        return;
    left = left / 2 < 1u << 16 ? 1u << 16 : left / 2;
    if (vm->next_gc > vm->bytes + left)
        vm->next_gc = vm->bytes + left;
}

/* A safe point before an allocation of about n bytes. */
void vm_room(VM *vm, size_t n) {
    if (!vm->gc_off && n >= mem_left(&vm->mem))
        vm_gc(vm);
}

/* The safe point of the interpreter loop. */
static inline void maybe_gc(VM *vm) {
    if ((vm->bytes > vm->next_gc || vm->gc_stress) && !vm->gc_off)
        vm_gc(vm);
}

/* ---- strings ---- */

Str *str_raw(VM *vm, size_t n) {
    if (n > INT32_MAX - 64)
        mem_oom(&vm->mem);
    Str *s = (Str *)alloc_object(vm, sizeof *s + n + 1, sizeof *s, O_STR);
    s->len = (uint32_t)n;
    s->s[n] = 0;
    return s;
}

/* Counts the characters of a text that has been filled in: every byte but continuation bytes. */
void str_done(Str *s) {
    uint32_t cps = 0;
    for (uint32_t i = 0; i < s->len; i++)
        cps += ((unsigned char)s->s[i] & 0xC0u) != 0x80u;
    s->cps = cps;
}

Str *str_new(VM *vm, const char *p, size_t n) {
    Str *s = str_raw(vm, n);
    if (n)
        memcpy(s->s, p, n);
    str_done(s);
    return s;
}

/* Eval advances by the width of each lead byte, even at a cut sequence. If a byte
 * cannot start a character it uses the byte length for the entire slice. */
static uint32_t slice_length(const unsigned char *s, uint32_t n) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < n; count++) {
        unsigned char b = s[i];
        if (b < 0x80)
            i++;
        else if (b < 0xc0 || b >= 0xfe)
            return n;
        else
            i += b < 0xe0 ? 2 : b < 0xf0 ? 3 : b < 0xf8 ? 4 : b < 0xfc ? 5 : 6;
    }
    return count;
}

Str *str_from_bytes(VM *vm, const void *data, size_t length) {
    Str *s = str_raw(vm, length);
    if (length)
        memcpy(s->s, data, length);
    s->cps = slice_length((const unsigned char *)s->s, s->len);
    return s;
}

/* The string of a name. There is one at a time; the name does not keep it alive, see sweep. */
Value str_atom(VM *vm, Atom *a) {
    if (!a->rt) {
        Str *s = str_new(vm, a->s, a->len);
        s->atom = a;
        a->rt = s;
    }
    return OBJV(a->rt);
}

Atom *str_to_atom(VM *vm, Str *s) {
    if (!s->atom)
        s->atom = atom_n(vm->at, s->s, s->len);
    return s->atom;
}

/* ---- arrays, objects, classes ---- */

/* Grow first so that failure leaves all elements and the old tag intact.
 * Expand backwards: each write may overlap only payloads already read. */
void arr_unpack(VM *vm, Arr *a) {
    if (!arr_tag(a))
        return;
    size_t bytes = mem_mul(&vm->mem, (size_t)a->cap, sizeof(Value));
    size_t extra = bytes - (size_t)a->cap * sizeof(int32_t);
    vm_room(vm, extra);
    a->v = mem_grow_array(&vm->mem, a->v, bytes);
    vm->bytes += extra;
    for (int i = a->n; i-- > 0;)
        a->v[i] = arr_get(a, (size_t)i);
    a->h.flag = 0;
}

/* Room for cap elements, at least doubling. A negative cap comes from an overflow of the caller. */
void arr_reserve(VM *vm, Arr *a, int cap) {
    if (cap < 0)
        mem_oom(&vm->mem);
    if (cap <= a->cap)
        return;
    int grown = a->cap < ARR_MIN_CAP ? ARR_MIN_CAP : a->cap;
    while (grown < cap)
        grown = grown > INT32_MAX / 2 ? cap : grown * 2;
    size_t width = arr_tag(a) ? sizeof(int32_t) : sizeof(Value);
    size_t bytes = mem_mul(&vm->mem, (size_t)grown, width);
    if (a->v == a->initial) {
        /* The original slots stay part of the object, even after it grows. */
        a->v = mem_alloc(&vm->mem, bytes);
        memcpy(a->v, a->initial, (size_t)a->n * sizeof(Value));
        vm->bytes += bytes;
    } else {
        a->v = mem_grow_array(&vm->mem, a->v, bytes);
        vm->bytes += (size_t)(grown - a->cap) * width;
    }
    a->cap = grown;
}

Arr *arr_new(VM *vm, int cap) {
    if (cap > 0 && cap <= ARR_MIN_CAP) {
        size_t bytes = sizeof(Arr) + ARR_MIN_CAP * sizeof(Value);
        Arr *a = (Arr *)alloc_object(vm, bytes, sizeof *a, O_ARR);
        a->v = a->initial;
        a->cap = ARR_MIN_CAP;
        return a;
    }
    Arr *a = (Arr *)vm_alloc(vm, sizeof *a, O_ARR);
    if (cap)
        arr_reserve(vm, a, cap);
    return a;
}

void arr_push(VM *vm, Arr *a, Value v) {
    if (a->n == INT32_MAX)
        mem_oom(&vm->mem);
    if (a->n == a->cap)
        arr_reserve(vm, a, a->n + 1);
    if (!arr_store(a, (size_t)a->n, v)) {
        arr_unpack(vm, a);
        a->v[a->n] = v;
    }
    a->n++;
}

/* May collect: the array has to be rooted. */
bool arr_resize(VM *vm, Arr *a, int size) {
    if (size < 0)
        return vm_throw(vm, "Negative array length");
    if (size > a->n)
        arr_unpack(vm, a);
    if (size > a->cap)
        vm_room(vm, mem_mul(&vm->mem, (size_t)size, 2 * sizeof(Value)));
    arr_reserve(vm, a, size);
    while (a->n < size)
        a->v[a->n++] = NULLV;
    a->n = size;
    return true;
}

AnonO *anon_new(VM *vm, int cap) {
    AnonO *o = (AnonO *)vm_alloc(vm, sizeof *o, O_ANON);
    if (cap) {
        o->k = mem_alloc(&vm->mem, (size_t)cap * sizeof *o->k);
        o->v = mem_alloc(&vm->mem, (size_t)cap * sizeof *o->v);
        o->cap = cap;
        vm->bytes += (size_t)cap * (sizeof *o->k + sizeof *o->v);
    }
    return o;
}

Value *anon_get(AnonO *o, Atom *k) {
    for (int i = 0; i < o->n; i++) {
        if (o->k[i] == k)
            return &o->v[i];
    }
    return NULL;
}

void anon_set(VM *vm, AnonO *o, Atom *k, Value v) {
    Value *p = anon_get(o, k);
    if (p) {
        *p = v;
        return;
    }
    if (o->n == o->cap) {
        int cap = o->cap ? o->cap * 2 : 4;
        o->k = mem_realloc(&vm->mem, o->k, (size_t)cap * sizeof *o->k);
        o->v = mem_realloc(&vm->mem, o->v, (size_t)cap * sizeof *o->v);
        vm->bytes += (size_t)(cap - o->cap) * (sizeof *o->k + sizeof *o->v);
        o->cap = cap;
    }
    o->k[o->n] = k;
    o->v[o->n++] = v;
}

Entry *table_get(Table *t, Atom *name) {
    if (!t->e)
        return NULL;
    for (uint32_t i = name->hash & t->mask;; i = (i + 1) & t->mask) {
        if (t->e[i].name == name)
            return &t->e[i];
        if (!t->e[i].name)
            return NULL;
    }
}

void table_put(Arena *a, Table *t, Entry e) {
    Entry *old = table_get(t, e.name);
    if (old) {
        *old = e;
        return;
    }
    if (!t->e || (uint32_t)t->n * 2 >= t->mask) {
        uint32_t cap = t->e ? (t->mask + 1) * 2 : 8;
        Entry *was = t->e;
        uint32_t old_places = t->e ? t->mask + 1 : 0;
        t->e = arena_alloc(a, sizeof *t->e * cap);
        t->mask = cap - 1;
        t->n = 0;
        for (uint32_t i = 0; i < old_places; i++) {
            if (was[i].name)
                table_put(a, t, was[i]);
        }
    }
    uint32_t i = e.name->hash & t->mask;
    while (t->e[i].name)
        i = (i + 1) & t->mask;
    t->e[i] = e;
    t->n++;
}

/* The class whose members a value has, NULL when it has none. */
Class *class_of(VM *vm, Value v) {
    if (v.t != V_OBJ)
        return NULL;
    switch (v.u.o->kind) {
    case O_INST:
        return AS(Inst, v)->cls;
    case O_STR:
        return vm->pr.c_string;
    case O_ARR:
        return AS(Arr, v)->h.flag == ARR_VECTOR && vm->pr.c_vector ? vm->pr.c_vector : vm->pr.c_array;
    case O_HANDLE:
        return AS(Handle, v)->tag == H_POS ? vm->pr.c_pos : NULL;
    case O_NATIVE:
        return class_named(vm, AS(NativeO, v)->type->s, AS(NativeO, v)->type->len);
    default:
        return NULL;
    }
}

Inst *inst_new(VM *vm, Class *c) {
    Inst *o = (Inst *)vm_alloc(vm, sizeof *o + (size_t)c->nfields * sizeof(Value), O_INST);
    o->cls = c;
    return o;
}

FuncO *func_new(VM *vm, Proto *p, int ncap) {
    FuncO *f = (FuncO *)vm_alloc(vm, sizeof *f + (size_t)ncap * sizeof(Value), O_FUNC);
    f->p = p;
    f->ncap = ncap;
    return f;
}

/* ---- value operations ---- */

bool truthy(Value v) {
    return v.t == V_BOOL && v.u.i;
}

/* The == of the language: texts by content, functions and enum values by what they were made from
 * as long as they carry nothing, other objects by identity. */
bool val_eq(Value a, Value b) {
    if (a.t != b.t) {
        if (a.t == V_INT && b.t == V_FLOAT)
            return (double)a.u.i == b.u.f;
        if (a.t == V_FLOAT && b.t == V_INT)
            return a.u.f == (double)b.u.i;
        return false;
    }
    switch (a.t) {
    case V_NULL:
        return true;
    case V_BOOL:
    case V_INT:
        return a.u.i == b.u.i;
    case V_FLOAT:
        return a.u.f == b.u.f;
    default:
        break;
    }
    if (a.u.o == b.u.o)
        return true;
    if (a.u.o->kind != b.u.o->kind)
        return false;
    if (a.u.o->kind == O_STR || a.u.o->kind == O_NATIVE_STRING) {
        Str *x = AS(Str, a), *y = AS(Str, b);
        return x->len == y->len && !memcmp(x->s, y->s, x->len);
    }
    if (a.u.o->kind == O_FUNC) {
        FuncO *x = AS(FuncO, a), *y = AS(FuncO, b);
        return x->p == y->p && !x->bound && !y->bound && x->ncap == 0 && y->ncap == 0;
    }
    if (a.u.o->kind == O_ENUM) {
        EnumV *x = AS(EnumV, a), *y = AS(EnumV, b);
        return x->c == y->c && x->n == 0 && y->n == 0;
    }
    return false;
}

/* The sign of a - b. *ok is false when the two have no order, or NaN is among them; every
 * comparison is false then. */
int val_cmp(Value a, Value b, bool *ok) {
    *ok = true;
    if ((a.t == V_INT || a.t == V_BOOL) && a.t == b.t)
        return (a.u.i > b.u.i) - (a.u.i < b.u.i);
    if ((a.t == V_INT || a.t == V_FLOAT) && (b.t == V_INT || b.t == V_FLOAT)) {
        double x = a.t == V_INT ? a.u.i : a.u.f, y = b.t == V_INT ? b.u.i : b.u.f;
        if (isnan(x) || isnan(y)) {
            *ok = false;
            return 0;
        }
        return (x > y) - (x < y);
    }
    if (is_obj(a, O_STR) && is_obj(b, O_STR)) {
        Str *x = AS(Str, a), *y = AS(Str, b);
        uint32_t n = x->len < y->len ? x->len : y->len;
        int order = n ? memcmp(x->s, y->s, n) : 0;
        if (order)
            return order < 0 ? -1 : 1;
        return (x->len > y->len) - (x->len < y->len);
    }
    if (a.t == V_NULL && b.t == V_NULL)
        return 0;
    if (a.t == V_OBJ && b.t == V_OBJ && a.u.o == b.u.o)
        return 0;
    if (is_obj(a, O_ENUM) && is_obj(b, O_ENUM)) { /* by the order of the constructors only */
        int x = AS(EnumV, a)->c->index, y = AS(EnumV, b)->c->index;
        if (x != y)
            return x < y ? -1 : 1;
    }
    *ok = false;
    return 0;
}

static bool is_subclass(Class *a, Class *b) {
    if (b->kind == CK_INTERFACE) {
        for (int i = 0; i < a->nif; i++) {
            if (a->ifaces[i] == b)
                return true;
        }
        return a == b;
    }
    for (; a; a = a->super) {
        if (a == b)
            return true;
    }
    return false;
}

/* Std.isOfType. Null is of no type. A Float without a fraction in the range of Int is an Int. */
bool val_is(VM *vm, Value v, Class *c) {
    (void)vm;
    if (v.t == V_NULL)
        return false;
    switch (c->core) {
    case CORE_INT:
        return v.t == V_INT || (v.t == V_FLOAT && v.u.f == floor(v.u.f) && v.u.f >= -2147483648.0 &&
                                v.u.f < 2147483648.0);
    case CORE_FLOAT:
        return v.t == V_INT || v.t == V_FLOAT;
    case CORE_BOOL:
        return v.t == V_BOOL;
    case CORE_DYNAMIC:
        return true;
    case CORE_CLASS:
        return is_obj(v, O_CLASS) && AS(Class, v)->kind != CK_ENUM;
    case CORE_ENUM:
        return is_obj(v, O_CLASS) && AS(Class, v)->kind == CK_ENUM;
    case CORE_STRING:
        return is_obj(v, O_STR);
    case CORE_ARRAY:
        return is_obj(v, O_ARR) && class_of(vm, v) == c;
    default:
        break;
    }
    if (is_obj(v, O_ARR))
        return class_of(vm, v) == c;
    if (is_obj(v, O_ENUM))
        return AS(EnumV, v)->c->en == c;
    if (is_obj(v, O_INST))
        return is_subclass(AS(Inst, v)->cls, c);
    if (is_obj(v, O_NATIVE)) {
        Class *cls = class_of(vm, v);
        return cls && is_subclass(cls, c);
    }
    return false;
}

/* ---- printing ----
 *
 * The text of a value, as Std.string gives it. A toString of the program may run in between and
 * throw; then everything here returns false at once. The roots of the arrays and enum values
 * around the one that threw stay on vm->temps until to_str restores its entry mark. */

static bool put_value(VM *vm, Buf *b, Value v, int depth);

/* Members of a structure are shown in the order in which Haxe keeps them, see Atom.order. */
static int compare_atom_order(const void *a, const void *b) {
    const Atom *x = *(Atom *const *)a, *y = *(Atom *const *)b;
    return (x->order > y->order) - (x->order < y->order);
}

/* What a toString has returned stands for the value it was asked for. */
static bool put_text_result(VM *vm, Buf *b, Value result, int depth) {
    ROOT(vm, result);
    bool ok = put_value(vm, b, result, depth + 1);
    vm->ntemps--;
    return ok;
}

/* A toString that is kept in a variable: called without a receiver. */
static bool put_call_result(VM *vm, Buf *b, Value fn, int depth) {
    if (!is_obj(fn, O_FUNC)) {
        Str *s;
        return to_str(vm, fn, &s) && vm_throw(vm, MSG_CANNOT_CALL, s->s);
    }
    Value result = NULLV;
    return vm_run(vm, fn, NULL, 0, &result) && put_text_result(vm, b, result, depth);
}

static bool put_structure(VM *vm, Buf *b, Value v, int depth) {
    AnonO *o = AS(AnonO, v);
    Value *to_string = anon_get(o, vm->a_toString);
    if (to_string)
        return put_call_result(vm, b, *to_string, depth);

    buf_putc(b, '{');
    /* a copy of the names, because printing a member may change the structure */
    int n = o->n;
    Atom **names = mem_alloc(&vm->mem, sizeof *names * (size_t)(n + 1));
    if (n)
        memcpy(names, o->k, sizeof *names * (size_t)n);
    qsort(names, (size_t)n, sizeof *names, compare_atom_order);
    mem_scratch(&vm->mem, names);
    ROOT(vm, v);
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        if (i)
            buf_puts(b, ", ");
        buf_put(b, names[i]->s, names[i]->len);
        buf_puts(b, ": ");
        Value *member = anon_get(o, names[i]);
        ok = put_value(vm, b, member ? *member : NULLV, depth + 1);
    }
    vm->ntemps--;
    mem_free(&vm->mem, names);
    buf_putc(b, '}');
    return ok;
}

static bool put_instance(VM *vm, Buf *b, Value v, int depth) {
    Inst *o = AS(Inst, v);
    if (o->cls->regex && is_obj(o->f[1], O_STR)) {
        buf_puts(b, AS(Str, o->f[1])->s);
        return true;
    }
    if (o->cls->to_string) {
        Value result = NULLV;
        return vm_call_proto(vm, o->cls->to_string, &v, 1, &result) &&
               put_text_result(vm, b, result, depth);
    }
    if (o->cls->text_field)
        return put_call_result(vm, b, o->f[o->cls->text_field - 1], depth);
    buf_put(b, o->cls->name->s, o->cls->name->len);
    return true;
}

static bool put_class(VM *vm, Buf *b, Value v, int depth) {
    Class *c = AS(Class, v);
    Entry *e = table_get(&c->stat, vm->a_toString);
    if (e && e->kind == E_SMETHOD) {
        Value result = NULLV;
        return vm_call_proto(vm, e->p, NULL, 0, &result) && put_text_result(vm, b, result, depth);
    }
    buf_puts(b, c->kind == CK_ENUM ? "Enum<" : "Class<");
    buf_put(b, c->name->s, c->name->len);
    buf_putc(b, '>');
    return true;
}

/* A value of the macro interface; only positions show what they are. */
static void put_handle(Buf *b, const Handle *h) {
    if (h->tag != H_POS) {
        buf_puts(b, "#abstract");
        return;
    }
    SrcFile *f = h->p;
    if (!f) {
        buf_puts(b, "#pos((unknown))");
        return;
    }
    int first = src_line(f, h->lo), last = src_line(f, h->hi);
    if (h->lo == h->hi)
        buf_printf(b, "#pos(%s:%d: character %d)", f->path, first, src_col(f, h->lo));
    else if (first == last)
        buf_printf(b, "#pos(%s:%d: characters %d-%d)", f->path, first, src_col(f, h->lo),
                   src_col(f, h->hi));
    else
        buf_printf(b, "#pos(%s:%d: lines %d-%d)", f->path, first, first, last);
}

static bool put_value(VM *vm, Buf *b, Value v, int depth) {
    if (depth > MAX_PRINT) {
        buf_puts(b, "<...>");
        return true;
    }

    char num[64];
    switch (v.t) {
    case V_NULL:
        buf_puts(b, "null");
        return true;
    case V_BOOL:
        buf_puts(b, v.u.i ? "true" : "false");
        return true;
    case V_INT:
        snprintf(num, sizeof num, "%d", (int)v.u.i);
        buf_puts(b, num);
        return true;
    case V_FLOAT:
        hx_fmt_float(v.u.f, num);
        buf_puts(b, num);
        return true;
    default:
        break;
    }

    /* a toString that prints itself comes back here with one more root each time */
    if (vm->ntemps > 200)
        return vm_throw(vm, MSG_STACK_OVERFLOW);
    switch (v.u.o->kind) {
    case O_NATIVE_STRING:
    case O_STR:
        buf_put(b, AS(Str, v)->s, AS(Str, v)->len);
        return true;
    case O_ARR: {
        Arr *a = AS(Arr, v);
        buf_putc(b, '[');
        ROOT(vm, v); /* printing an element may take the array out of what held it */
        for (int i = 0; i < a->n; i++) {
            if (i)
                buf_putc(b, ',');
            if (!put_value(vm, b, arr_get(a, (size_t)i), depth + 1))
                return false;
        }
        vm->ntemps--;
        buf_putc(b, ']');
        return true;
    }
    case O_ENUM: {
        EnumV *e = AS(EnumV, v);
        buf_put(b, e->c->name->s, e->c->name->len);
        if (!e->n)
            return true;
        buf_putc(b, '(');
        ROOT(vm, v);
        for (int i = 0; i < e->n; i++) {
            if (i)
                buf_putc(b, ',');
            if (!put_value(vm, b, e->a[i], depth + 1))
                return false;
        }
        vm->ntemps--;
        buf_putc(b, ')');
        return true;
    }
    case O_ANON:
        return put_structure(vm, b, v, depth);
    case O_INST:
        return put_instance(vm, b, v, depth);
    case O_CLASS:
        return put_class(vm, b, v, depth);
    case O_HANDLE:
        put_handle(b, AS(Handle, v));
        return true;
    case O_FUNC:
        buf_puts(b, AS(FuncO, v)->bound ? "#closure" : "#fun");
        return true;
    case O_NATIVE:
        buf_puts(b, AS(NativeO, v)->type->s);
        return true;
    default:
        buf_puts(b, "#handle");
        return true;
    }
}

enum { INT_TEXT = 12 };

/* Writes an int to the end of a buffer of INT_TEXT bytes, without a zero behind it. Returns the
 * first character and gives the length. */
static const char *format_int(char *buffer, int32_t v, size_t *length) {
    uint32_t rest = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    size_t i = INT_TEXT;
    do {
        buffer[--i] = (char)('0' + rest % 10);
        rest /= 10;
    } while (rest);
    if (v < 0)
        buffer[--i] = '-';
    *length = INT_TEXT - i;
    return buffer + i;
}

/* False when a toString has thrown. The new string is not rooted. */
bool to_str(VM *vm, Value v, Str **out) {
    if (is_obj(v, O_STR)) {
        *out = AS(Str, v);
        return true;
    }
    if (is_obj(v, O_NATIVE_STRING)) {
        Str *s = AS(Str, v);
        *out = str_from_bytes(vm, s->s, s->len);
        return true;
    }
    if (v.t == V_INT) {
        char digits[INT_TEXT];
        size_t n;
        const char *s = format_int(digits, v.u.i, &n);
        *out = str_new(vm, s, n);
        return true;
    }
    int temps = vm->ntemps;
    ROOT(vm, v);
    Buf b;
    buf_init(&b, &vm->mem);
    bool ok = put_value(vm, &b, v, 0);
    vm->ntemps = temps;
    if (ok)
        *out = str_new(vm, b.n ? b.s : "", b.n);
    buf_free(&b);
    return ok;
}

/* ---- exceptions ----
 *
 * To throw is to put the value in vm->exc and to return false. The loop then finds the handler, see
 * unwind_to_handler. `noted` false asks it to record the trace of a new exception. */

bool vm_throw_value(VM *vm, Value v) {
    vm->exc = v;
    vm->noted = vm->exc_native = false;
    return false;
}

bool vm_throw(VM *vm, const char *fmt, ...) {
    Buf b;
    buf_init(&b, &vm->mem);
    va_list ap;
    va_start(ap, fmt);
    buf_vprintf(&b, fmt, ap);
    va_end(ap);
    vm->exc = OBJV(str_new(vm, b.n ? b.s : "", b.n));
    vm->noted = vm->exc_native = false;
    buf_free(&b);
    return false;
}

/* eval reports some native failures outside try/catch. Propagate through the VM, never terminate
 * the process or bypass the host's cleanup. */
bool vm_eval_error(VM *vm, const char *message) {
    if (!vm->invocation || vm->mac)
        return vm_throw(vm, "%s", message);
    vm->hard = true;
    vm->eval_error = message;
    return vm_throw_value(vm, NULLV);
}

/* Replaces a ValueException by what it carries and leaves other values alone. */
void vm_unwrap(VM *vm, Value *v) {
    if (val_is(vm, *v, vm->pr.c_value_exception)) {
        Entry *e = table_get(&vm->pr.c_value_exception->inst, vm->a_value);
        if (e && e->kind == E_FIELD_)
            *v = AS(Inst, *v)->f[e->idx];
    }
}

/* Puts a value that is no haxe.Exception into a new ValueException. Its constructor runs program
 * code and may throw; the frames can have moved afterwards. */
bool vm_wrap(VM *vm, Value *v) {
    if (is_obj(*v, O_INST) && AS(Inst, *v)->cls->is_exception)
        return true;
    ROOT(vm, *v);
    Value args[3] = {*v, NULLV, *v}; /* value, previous, native */
    bool ok = vm_new(vm, vm->pr.c_value_exception, args, 3, v);
    vm->ntemps--;
    return ok;
}

/* ---- fields ---- */

/* A method taken from an object, as a function value that remembers it. */
static Value bind_method(VM *vm, Proto *p, Value self) {
    FuncO *f = func_new(vm, p, 0);
    f->self = self;
    f->bound = true;
    return OBJV(f);
}

/* Dynamic calls can supply a different number of values from the declared arguments. Keep that
 * count, including across a reload. */
EnumV *vm_new_enum(VM *vm, Ctor *ctor, int count) {
    int cap = count > ctor->n ? count : ctor->n;
    if (count < 0 || (size_t)cap > (SIZE_MAX - sizeof(EnumV)) / sizeof(Value))
        mem_oom(&vm->mem);
    EnumV *e = (EnumV *)vm_alloc(vm, sizeof *e + (size_t)cap * sizeof(Value), O_ENUM);
    e->c = ctor;
    e->n = count;
    return e;
}

/* A static, or a constructor of an enum. */
static Value get_class_member(VM *vm, Class *cls, Atom *name) {
    /* Reads search the parent chain. Enumeration, hasField and writes are limited to the class that
     * owns the field. */
    Entry *e = NULL;
    for (Class *base = cls; base && !e; base = base->super)
        e = table_get(&base->stat, name);
    if (e && e->kind == E_STATIC)
        return vm->pr.globals[e->idx];
    if (e)
        return e->p->swap ? vm->swaps[e->p->swap - 1] : OBJV(func_new(vm, e->p, 0));
    if (cls->meta && !strcmp(name->s, "__meta__"))
        return OBJV(cls->meta);
    if (cls->kind != CK_ENUM)
        return NULLV;
    for (int i = 0; i < cls->nctors; i++) {
        Ctor *ctor = cls->ctors[i];
        if (ctor->name != name)
            continue;
        if (ctor->args)
            return vm_ctor_function(vm, ctor);
        if (ctor->single.t == V_NULL)
            ctor->single = OBJV(vm_new_enum(vm, ctor, 0));
        return ctor->single;
    }
    return NULLV;
}

/* Reads a member by name, for every kind of value. A name that nobody declares reads as null; it is
 * an error only for null itself and for objects of the host. Methods come out bound to o. */
bool vm_get_field(VM *vm, Value o, Atom *name, Value *out) {
    *out = NULLV;
    if (o.t != V_OBJ) {
        if (o.t == V_NULL)
            return vm_throw(vm, MSG_FIELD_ACCESS_ON_NULL);
        return true;
    }
    switch (o.u.o->kind) {
    case O_ANON: {
        Value *member = anon_get(AS(AnonO, o), name);
        if (member)
            *out = *member;
        return true;
    }
    case O_INST: {
        Entry *e = table_get(&AS(Inst, o)->cls->inst, name);
        if (!e)
            return true;
        *out = e->kind == E_FIELD_ ? AS(Inst, o)->f[e->idx] : bind_method(vm, e->p, o);
        return true;
    }
    case O_CLASS:
        *out = get_class_member(vm, AS(Class, o), name);
        return true;
    case O_STR:
        if (name == vm->a_length) {
            *out = INTV((int32_t)AS(Str, o)->cps);
            return true;
        }
        break;
    case O_ARR:
        if (name == vm->a_length) {
            *out = INTV(AS(Arr, o)->n);
            return true;
        }
        break;
    case O_NATIVE: {
        Class *cls = class_of(vm, o);
        Entry *e = cls ? table_get(&cls->inst, name) : NULL;
        if (!e || e->kind != E_METHOD)
            return vm_throw(vm, "Host object %s has no field %s", AS(NativeO, o)->type->s, name->s);
        *out = bind_method(vm, e->p, o);
        return true;
    }
    default:
        return true;
    }

    /* a method of String or Array */
    Class *cls = class_of(vm, o);
    Entry *e = cls ? table_get(&cls->inst, name) : NULL;
    if (e && e->kind == E_METHOD)
        *out = bind_method(vm, e->p, o);
    return true;
}

/* The error of the library's natives for an argument of the wrong kind, named as eval does it. */
bool vm_unexpected(VM *vm, Value v, const char *want) {
    static const char *const object_kinds[] = {
        [O_STR] = "VString",
        [O_NATIVE_STRING] = "VNativeString",
        [O_ARR] = "VArray",
        [O_ANON] = "VObject",
        [O_INST] = "VInstance",
        [O_ENUM] = "VEnumValue",
        [O_FUNC] = "VFunction",
        [O_CELL] = "VInstance",
        [O_CLASS] = "VPrototype",
    };
    if (v.t == V_NULL)
        return vm_throw(vm, MSG_NULL_ACCESS);
    Str *s;
    if (!to_str(vm, v, &s))
        return false;

    const char *kind = "VInstance";
    if (v.t == V_BOOL)
        kind = v.u.i ? "VTrue" : "VFalse";
    else if (v.t == V_INT)
        kind = "VInt32";
    else if (v.t == V_FLOAT)
        kind = "VFloat";
    else if (is_obj(v, O_FUNC) && AS(FuncO, v)->bound)
        kind = "VFieldClosure";
    else if (v.u.o->kind <= O_CLASS)
        kind = object_kinds[v.u.o->kind];
    return vm_throw(vm, "Unexpected value %s(%s), expected %s", kind, s->s, want);
}

/* The error of an instruction for the same, which does not name the kind. */
static bool throw_unexpected(VM *vm, Value v, const char *want) {
    if (v.t == V_NULL)
        return vm_throw(vm, MSG_NULL_ACCESS);
    Str *s;
    return to_str(vm, v, &s) && vm_throw(vm, "Unexpected value %s, expected %s", s->s, want);
}

/* Could the value be what the program was typed to have there? want is a name from Site.want, told
 * apart by its first letters: "string", "array" or "Array", "instance", or a class of its own such
 * as "Bytes". */
static bool has_wanted_kind(Value v, const char *want) {
    if (v.t != V_OBJ)
        return false;
    switch (want[0]) {
    case 's':
        return v.u.o->kind == O_STR;
    case 'a':
    case 'A':
        return v.u.o->kind == O_ARR;
    default:
        return v.u.o->kind == O_INST || (v.u.o->kind == O_STR && want[1] == 'n');
    }
}

static bool throw_not_array(VM *vm, Value v) {
    return throw_unexpected(vm, v, "Array");
}

/* A static method gives way to another value. Functions made of it before stay what they are; code
 * that calls it finds a stand-in where the method was. Calls that inlined the method keep it. */
bool vm_swap_method(VM *vm, Entry *e, Value v) {
    if (e->p->swap) {
        vm->swaps[e->p->swap - 1] = v;
        return true;
    }

    ROOT(vm, v);
    vm->swaps = mem_realloc(&vm->mem, vm->swaps, sizeof *vm->swaps * (size_t)(vm->nswaps + 1));
    Proto *old = e->p, *stand_in = mem_alloc(&vm->mem, sizeof *stand_in);
    vm->ntemps--;
    *stand_in = (Proto){
        .name = old->name,
        .cls = old->cls,
        .nargs = old->nargs,
        .nregs = old->nregs,
        .file = old->file,
        .hidden = true,
        .varargs = true,
    };
    vm->swaps[vm->nswaps++] = v;
    stand_in->swap = vm->nswaps;

    for (int i = 0; !old->inlined && i < vm->pr.protos.n; i++) {
        if (vm->pr.protos.v[i] == old)
            vm->pr.protos.v[i] = stand_in;
    }
    /* Maps may no longer skip a function they are made of. */
    for (int i = 0; old->map_op && i < vm->pr.classes.n; i++)
        vm->pr.classes.v[i]->plain_map = false;
    e->p = stand_in;
    return true;
}

/* Writes a member by name. Only structures take a name they do not have yet. */
bool vm_set_field(VM *vm, Value o, Atom *name, Value v) {
    if (o.t == V_NULL)
        return vm_throw(vm, MSG_FIELD_ACCESS_ON_NULL);
    if (is_obj(o, O_ARR) && name == vm->a_length && AS(Arr, o)->h.flag != ARR_VECTOR) {
        if (v.t != V_INT && v.t != V_FLOAT)
            return vm_unexpected(vm, v, "int");
        return arr_resize(vm, AS(Arr, o), v.t == V_INT ? v.u.i : hx_f2i(v.u.f));
    }
    if (is_obj(o, O_ANON)) {
        anon_set(vm, AS(AnonO, o), name, v);
        return true;
    }
    if (is_obj(o, O_INST)) {
        Entry *e = table_get(&AS(Inst, o)->cls->inst, name);
        if (e && e->kind == E_FIELD_) {
            AS(Inst, o)->f[e->idx] = v;
            return true;
        }
        return vm_throw(vm, "Cannot set field %s of %s", name->s, AS(Inst, o)->cls->name->s);
    }
    if (is_obj(o, O_CLASS)) {
        Entry *e = table_get(&AS(Class, o)->stat, name);
        if (e && e->kind == E_STATIC) {
            vm->pr.globals[e->idx] = v;
            return true;
        }
        if (e && e->kind == E_SMETHOD)
            return vm_swap_method(vm, e, v);
    }
    if (is_obj(o, O_CLASS))
        return vm_throw(vm, "Cannot set field %s", name->s);
    return vm_unexpected(vm, o, "object");
}

/* ---- the register stack ----
 *
 * The stack starts as one small block and grows by further ones, see StackBlock. A frame that does
 * not fit into the top block gets a new block, into which its arguments are copied; returning from
 * the first frame of a block pops it. Popped blocks go to vm->spare_blocks for the next time and
 * are the first thing released when memory is short (Mem.reclaim). */

/* Blocks stay at a fixed address, including during calls from a native back into the interpreter.
 * Only inactive blocks ever enter the cache. */
static StackBlock *new_block(VM *vm, int capacity) {
    size_t bytes = sizeof(StackBlock) + (size_t)capacity * sizeof(Value);
    StackBlock *b = mem_alloc(&vm->mem, bytes);
    vm->stack_bytes += bytes;
    b->capacity = capacity;
    b->safe = 0;
    return b;
}

StackBlock *vm_stack_root(VM *vm, int maximum) {
    int size = vm->stack_config.initial;
    StackBlock *b = new_block(vm, size < maximum ? size : maximum);
    b->prev = NULL;
    b->first = b->origin = 0;
    b->limit = maximum;
    return b;
}

void vm_stack_free(VM *vm, StackBlock *top) {
    while (top) {
        StackBlock *next = top->prev;
        vm->stack_bytes -= sizeof *top + (size_t)top->capacity * sizeof(Value);
        mem_free(&vm->mem, top);
        top = next;
    }
}

void vm_stack_trim(Mem *mem) {
    /* Mem is the first member of HxlVM. No stored back pointer is needed when reload moves the old
     * VM. This hook does not allocate or run GC. */
    VM *vm = (VM *)mem;
    vm_stack_free(vm, vm->spare_blocks);
    vm->spare_blocks = NULL;
    mem->reclaim = NULL;
}

static void pop_block(VM *vm) {
    StackBlock *b = vm->stack;
    vm->stack = b->prev;
    /* A succession of unusually wide frames can request many different sizes. Do not retain more
     * than one main stack budget in blocks. */
    if (vm->stack_bytes > (size_t)vm->stack_config.maximum * sizeof(Value)) {
        b->prev = NULL;
        vm_stack_free(vm, b);
        return;
    }
    b->prev = vm->spare_blocks;
    vm->spare_blocks = b;
    vm->mem.reclaim = vm_stack_trim;
}

/* Drops the frames from number count on, with their blocks. Also used for nonlocal exits, which can
 * skip several interpreter loops. */
void vm_restore_frames(VM *vm, int count) {
    while (vm->stack && vm->stack->prev && vm->stack->first >= count)
        pop_block(vm);
    vm->nframes = count;
}

/* The capacity for a new block of size slots, less when the memory budget would not cover it
 * but still has room for the needed ones: growth slack must not by itself exhaust a small host
 * budget. */
static int fit_block_size(VM *vm, int size, int need) {
    size_t overhead = sizeof(MemHdr) + sizeof(StackBlock);
    size_t target = overhead + (size_t)size * sizeof(Value);
    if (mem_left(&vm->mem) >= target)
        return size;
    vm_stack_trim(&vm->mem);
    size_t left = mem_left(&vm->mem);
    if (left >= target)
        return size;
    int room = left > overhead ? (int)((left - overhead) / sizeof(Value) / 2) : 0;
    return room > need ? room : need;
}

/* A block to go on top for a frame that starts at base of the present one and needs `need` slots.
 * Each is twice as large as the one before, up to the logical limit. It is not yet vm->stack: the
 * caller makes it so once nothing can fail any more. */
static StackBlock *acquire_block(VM *vm, int base, int need) {
    StackBlock *old = vm->stack;
    int limit = old->limit - base;
    int size = old->capacity > limit / 2 ? limit : old->capacity * 2;
    if (size < need)
        size = need;

    StackBlock **link = &vm->spare_blocks;
    while (*link && (*link)->capacity != size)
        link = &(*link)->prev;
    StackBlock *b = *link;
    if (b) {
        *link = b->prev;
        if (!vm->spare_blocks)
            vm->mem.reclaim = NULL;
    } else
        b = new_block(vm, fit_block_size(vm, size, need));

    b->prev = old;
    b->first = vm->nframes;
    b->origin = old->origin + base;
    b->limit = limit;
    return b;
}

/* The first call of a machine makes its stack. */
static void ensure_stack(VM *vm) {
    if (!vm->stack) {
        vm->stack = vm_stack_root(vm, vm->stack_config.maximum);
        vm->bytes = vm->mem.used;
        vm->next_gc = vm->bytes + GC_HEADROOM;
        vm_pace(vm);
    }
    if (!vm->frames) {
        vm->cap_frames = 32;
        vm->frames = mem_alloc(&vm->mem, sizeof *vm->frames * (size_t)vm->cap_frames);
    }
}

/* ---- calls ----
 *
 * From the outside in: guarded_call (host.c) catches running out of memory and turns an exception
 * into a message. vm_call_proto, vm_run and vm_new are for C code that already runs under such a
 * guard; they give an exception back as false. All end in call_c, which starts a nested loop. Only
 * vm_try_leaf goes without the guard, for functions that can do neither. Within the loop, calls of
 * bytecode do not come here at all: see `call` in run. */

/* GCC builds of the single-file library may lack CMake's -falign-functions.
 * On x86-64, shifting this loop by half a cache line can slow dispatch markedly. */
#if defined(__GNUC__) && defined(__x86_64__) && !defined(__clang__)
static bool run(VM *vm, Value *result) __attribute__((aligned(64)));
#else
static bool run(VM *vm, Value *result);
#endif

/* The core types count their arguments, everything else only notices. */
static bool throw_too_many(VM *vm, Proto *p, int n) {
    static const char *const core[] = {
        "Array",
        "String",
        "Math",
        "Std",
        "Type",
        "Reflect",
        "Sys",
        "EReg",
        "Date",
        "haxe.io.Bytes",
        "haxe.ds.StringMap",
        "haxe.ds.IntMap",
        "haxe.ds.ObjectMap",
    };
    for (size_t i = 0; p->cls && i < sizeof core / sizeof *core; i++) {
        if (!strcmp(p->cls, core[i]))
            return vm_throw(vm, "Invalid number of call arguments: Expected %d, got %d",
                            p->nargs > 1 ? p->nargs : 1, n);
    }
    return vm_throw(vm, "Something went wrong");
}

/* A spent budget ends everything up to the call of the host. */
static bool throw_out_of_steps(VM *vm) {
    vm->hard = true;
    return vm_throw(vm, MSG_STEP_LIMIT);
}

/* Calls a function without bytecode: a native, one of the host, or the stand-in of a swapped
 * method. a holds the n arguments and is written up to p->nargs, which is why every frame has 64
 * slots to spare. The arguments stay rooted by their registers or by call_c. */
static bool call_native(VM *vm, Proto *p, Value *a, int n, Value *ret) {
    *ret = NULLV;
    if (p->swap) {
        Value args[64];
        if (n > 60)
            return vm_throw(vm, MSG_TOO_MANY_ARGUMENTS);
        if (n)
            memcpy(args, a, sizeof *args * (size_t)n);
        return vm_run(vm, vm->swaps[p->swap - 1], args, n, ret);
    }
    if (n > p->nargs && !p->varargs)
        return throw_too_many(vm, p, n);
    for (int i = n; i < p->nargs; i++)
        a[i] = NULLV;
    if (!p->native)
        return host_call(vm, p, a, n, ret);
    if (p->native(vm, a, n, ret))
        return true;
    if (!vm->noted)
        vm->exc_native = true;
    return false;
}

/* The slow way into a function of bytecode, whose frame is to start at *base: refuses the call, or
 * makes room for the frame. The callers have tested whether this is needed at all.
 *
 * The bytecode arguments already overlap the caller's frame. They are copied only when changing
 * blocks, and *base is then the place in the new block. C callers (from_code false) supply their
 * arguments afterwards. All allocations precede publication of the new block and frame. */
static bool prepare_call(VM *vm, Proto *p, int *base, int n, bool from_code) {
    if (n > p->nargs)
        return throw_too_many(vm, p, n);
    if (vm->steps >= vm->max_steps) {
        vm->steps++;
        return throw_out_of_steps(vm);
    }
    StackBlock *b = vm->stack;
    int need = p->nregs + 64; /* see call_native */
    if (vm->nframes >= vm->max_frames || need > b->limit - *base) {
        vm->steps++;
        return vm_throw(vm, MSG_STACK_OVERFLOW);
    }

    if (vm->nframes == vm->cap_frames) {
        vm->frames =
            mem_realloc(&vm->mem, vm->frames, sizeof *vm->frames * (size_t)vm->cap_frames * 2);
        vm->cap_frames *= 2;
    }
    int copied = 0;
    if (need > b->capacity - *base) {
        StackBlock *next = acquire_block(vm, *base, need);
        if (from_code && n) {
            memcpy(next->slots, b->slots + *base, (size_t)n * sizeof(Value));
            copied = n;
        }
        vm->stack = b = next;
        *base = 0;
    }

    /* Extend the initialized prefix over the frame. Going 1024 slots further keeps the next calls
     * out of this function. */
    int end = *base + need;
    if (end > b->safe) {
        if (b->capacity - end > 1024)
            end += 1024;
        else
            end = b->capacity;
        for (int i = copied > b->safe ? copied : b->safe; i < end; i++)
            b->slots[i] = NULLV;
        b->safe = end;
    }
    return true;
}

/* Entry from C or a newly started thread: puts a frame marked RES_ENTRY on top, for run to start
 * with. No pointer into a previous register window has to move, even if this function needs a whole
 * block. shift: the receiver of the bound function fn goes in front of the arguments. */
static bool push_entry_frame(VM *vm, Proto *p, FuncO *fn, int base, const Value *args, int n,
                             bool shift) {
    int total = n + (shift ? 1 : 0);
    if ((total > p->nargs || vm->steps >= vm->max_steps || vm->nframes >= vm->max_frames ||
         vm->nframes == vm->cap_frames || base + p->nregs + 64 > vm->stack->safe) &&
        !prepare_call(vm, p, &base, total, false))
        return false;

    vm->steps++;
    Value *r = vm->stack->slots + base;
    int k = 0;
    if (shift)
        r[k++] = fn->self;
    for (int i = 0; i < n; i++)
        r[k++] = args[i];
    for (; k < p->nargs; k++)
        r[k] = NULLV;
    vm->frames[vm->nframes++] =
        (Frame){.p = p, .fn = fn, .pc = p->code, .base = base, .res = RES_ENTRY};
    return true;
}

/* The first slot of the top block behind the running frame. */
static int stack_top(VM *vm) {
    if (!vm->nframes)
        return 0;
    Frame *f = &vm->frames[vm->nframes - 1];
    return f->base + f->p->nregs;
}

/* A native has no frame, so its arguments are kept alive on vm->temps. */
static bool call_native_from_c(VM *vm, Proto *p, FuncO *fn, Value *args, int n, Value *ret,
                               bool shift) {
    Value all[64];
    int count = 0;
    if (n + (shift ? 1 : 0) > 60 || p->nargs > 60)
        return throw_too_many(vm, p, n);
    if (shift)
        all[count++] = fn->self;
    for (int i = 0; i < n; i++)
        all[count++] = args[i];
    if (vm->ntemps + count > 240)
        return vm_throw(vm, MSG_STACK_OVERFLOW);
    int temps = vm->ntemps;
    for (int i = 0; i < count; i++)
        ROOT(vm, all[i]);
    bool ok = call_native(vm, p, all, count, ret);
    vm->ntemps = temps;
    return ok;
}

/* Calls p from C and waits for its result. fn is the function value it belongs to, or NULL. The C
 * stack grows with every such call, hence the limit on vm->depth. */
static bool call_c(VM *vm, Proto *p, FuncO *fn, Value *args, int n, Value *ret, bool shift) {
    ensure_stack(vm);
    int base = stack_top(vm);
    if (vm->depth > 180)
        return vm_throw(vm, MSG_STACK_OVERFLOW);
    if (!p->code)
        return call_native_from_c(vm, p, fn, args, n, ret, shift);
    if (!push_entry_frame(vm, p, fn, base, args, n, shift))
        return false;
    vm->depth++;
    bool ok = run(vm, ret);
    vm->depth--;
    if (vm->exiting)
        return false; /* natives that call again have to stop, too */
    return ok;
}

/* Calls a function of the host's choice without the guard, when the verifier has proved that its
 * frame uses only scalar registers and cannot reach an allocation or an exception. Nothing is
 * changed before all arguments have been accepted. All other calls (including re-entry, memory
 * pressure, and calls with borrowed values) stay guarded. It uses the ordinary interpreter,
 * including its exact arithmetic semantics. */
bool vm_try_leaf(VM *vm, Proto *p, size_t argc, const HxlValue *args, HxlValue *out) {
    if (!p->scalar_leaf || argc != (size_t)p->nargs || (argc && !args) || vm->busy ||
        vm->nborrowed || vm->mem.limit || vm->mem.up || vm->gc_stress || vm->nframes || vm->cur ||
        vm->exiting || vm->hard || vm->ntemps || vm->errs.n || !vm->stack || !vm->frames ||
        vm->max_frames <= 0 || !vm->max_steps || p->swap || vm->stack->safe < p->nregs + 64)
        return false;

    /* the registers behind the last frame are free, so a refusal halfway leaves nothing to undo */
    Value *r = vm->stack->slots;
    for (size_t i = 0; i < argc; i++) {
        const HxlValue *v = &args[i];
        switch (p->tags[i].kind) {
        case CORE_INT:
            if (v->kind != HXL_INT)
                return false;
            r[i] = INTV(v->as.i32);
            break;
        case CORE_FLOAT:
            if (v->kind != HXL_FLOAT)
                return false;
            r[i] = FLOATV(v->as.f64);
            break;
        case CORE_BOOL:
            if (v->kind != HXL_BOOL)
                return false;
            r[i] = BOOLV(v->as.boolean);
            break;
        default:
            return false;
        }
    }

    vm->steps = 1;
    vm->exc_file = NULL;
    vm->ntrace = 0;
    vm->frames[0] = (Frame){.p = p, .pc = p->code, .res = RES_ENTRY};
    vm->nframes = 1;
    Value result;
    run(vm, &result);
    if (out) {
        if (result.t == V_INT)
            *out = hxl_int(result.u.i);
        else if (result.t == V_FLOAT)
            *out = hxl_float(result.u.f);
        else if (result.t == V_BOOL)
            *out = hxl_bool(result.u.i != 0);
        else
            *out = (HxlValue){.kind = HXL_VOID};
    }
    return true;
}

bool vm_call_proto(VM *vm, Proto *p, Value *args, int n, Value *ret) {
    return call_c(vm, p, NULL, args, n, ret, false);
}

bool vm_run(VM *vm, Value fn, Value *args, int n, Value *ret) {
    if (!is_obj(fn, O_FUNC)) {
        Str *s;
        if (!to_str(vm, fn, &s))
            return false;
        return vm_throw(vm, MSG_CANNOT_CALL, s->s);
    }
    FuncO *f = AS(FuncO, fn);
    return call_c(vm, f->p, f, args, n, ret, f->bound);
}

/* Makes an instance and runs its constructor. *ret is the object even when that has thrown. */
bool vm_new(VM *vm, Class *c, Value *args, int n, Value *ret) {
    Value self = OBJV(inst_new(vm, c)), ignored;
    ROOT(vm, self);
    bool ok = true;
    if (c->ctor) {
        Value all[62];
        if (n > 60) {
            vm->ntemps--;
            return vm_throw(vm, MSG_TOO_MANY_CONSTRUCTOR_ARGUMENTS);
        }
        all[0] = self;
        for (int i = 0; i < n; i++)
            all[i + 1] = args[i];
        ok = vm_call_proto(vm, c->ctor, all, n + 1, &ignored);
    }
    vm->ntemps--;
    *ret = self;
    return ok;
}

/* ---- arithmetic slow paths ---- */

static bool numeric(Value v) {
    return v.t == V_INT || v.t == V_FLOAT;
}

static double num(Value v) {
    return v.t == V_INT ? v.u.i : v.u.f;
}

/* + when at least one side is a string. The result is not rooted. */
static bool concat(VM *vm, Value a, Value b, Value *out) {
    if (a.t == V_INT || b.t == V_INT) { /* the other one is a string, and to_str is not needed */
        char buffer[INT_TEXT];
        size_t ndigits;
        bool int_first = a.t == V_INT;
        const char *digits = format_int(buffer, a.t == V_INT ? a.u.i : b.u.i, &ndigits);
        Str *text = AS(Str, int_first ? b : a);
        ROOT(vm, OBJV(text));
        vm_room(vm, ndigits + text->len + 64);
        vm->ntemps--;
        Str *s = str_raw(vm, ndigits + text->len);
        memcpy(s->s + (int_first ? ndigits : 0), text->s, text->len);
        memcpy(s->s + (int_first ? 0 : text->len), digits, ndigits);
        s->cps = text->cps + (uint32_t)ndigits;
        *out = OBJV(s);
        return true;
    }

    Str *left, *right;
    int temps = vm->ntemps;
    if (!to_str(vm, a, &left))
        return false;
    ROOT(vm, OBJV(left));
    if (!to_str(vm, b, &right)) {
        vm->ntemps = temps;
        return false;
    }
    ROOT(vm, OBJV(right));
    vm_room(vm, (size_t)left->len + right->len + 64);
    Str *s = str_raw(vm, (size_t)left->len + right->len);
    memcpy(s->s, left->s, left->len);
    memcpy(s->s + left->len, right->s, right->len);
    s->cps = left->cps + right->cps;
    vm->ntemps = temps;
    *out = OBJV(s);
    return true;
}

static bool throw_invalid_operation(VM *vm, Value a, const char *op, Value b) {
    Str *left, *right;
    int temps = vm->ntemps;
    if (!to_str(vm, a, &left))
        return false;
    ROOT(vm, OBJV(left));
    if (!to_str(vm, b, &right)) {
        vm->ntemps = temps;
        return false;
    }
    vm->ntemps = temps; /* nothing collects between here and the use of the two texts */
    return vm_throw(vm, "Invalid operation: %s %s %s", left->s, op, right->s);
}

/* What the fast ways of the loop leave over: mixed numbers, strings and errors. Two ints never get
 * here. op is one of I_ADD..I_XOR, and the signs are in that order (ORDER OP). */
static bool arith(VM *vm, int op, Value a, Value b, Value *out) {
    static const char *const names[] = {"+", "-", "*", "/", "%", "<<", ">>", ">>>", "&", "|", "^"};
    if (!numeric(a) || !numeric(b)) {
        if (op == I_ADD && (is_obj(a, O_STR) || is_obj(b, O_STR)))
            return concat(vm, a, b, out);
        return throw_invalid_operation(vm, a, names[op - I_ADD], b);
    }
    double x = num(a), y = num(b);
    switch (op) {
    case I_ADD:
        *out = FLOATV(x + y);
        return true;
    case I_SUB:
        *out = FLOATV(x - y);
        return true;
    case I_MUL:
        *out = FLOATV(x * y);
        return true;
    case I_DIV:
        *out = FLOATV(x / y);
        return true;
    case I_MOD:
        *out = FLOATV(fmod(x, y));
        return true;
    default:
        return throw_invalid_operation(vm, a, names[op - I_ADD], b);
    }
}

/* ---- unwinding and traces ---- */

/* Takes frames off until one has a handler for the place it was at, and lets that frame go on
 * there. False when the frame that was entered from C is gone, too: the exception is then its
 * caller's. With `hard` or `exiting` set no handler counts. The first match wins, so inner ones
 * come first. */
static bool unwind_to_handler(VM *vm) {
    for (;;) {
        Frame *f = &vm->frames[vm->nframes - 1];
        int pc = (int)(f->pc - f->p->code) - 1; /* f->pc is behind the instruction that threw */
        for (int i = 0; !vm->hard && !vm->exiting && i < f->p->nh; i++) {
            Handler *h = &f->p->h[i];
            if (pc >= h->from && pc < h->to) {
                f->pc = f->p->code + h->target;
                return true;
            }
        }
        vm->nframes--;
        if (vm->nframes == vm->stack->first && vm->stack->prev)
            pop_block(vm);
        if (f->res & RES_ENTRY)
            return false;
    }
}

/* The call that frame i stands for, when it is a call the program sees as inlined, or NULL.
 * Bytecode keeps a real frame for inline calls. A trace instead shows the caller at its pending
 * call instruction, once per visible frame. */
static const InlineSite *find_inline_site(const VM *vm, int i) {
    if (!i || (vm->frames[i].res & RES_ENTRY))
        return NULL;
    const Frame *caller = &vm->frames[i - 1];
    const Proto *p = caller->p;
    if (!p->ninline || caller->pc == p->code)
        return NULL;
    int pc = (int)(caller->pc - p->code) - 1;
    int lo = 0, hi = p->ninline;
    while (lo < hi) {
        int middle = lo + (hi - lo) / 2;
        if (p->inline_sites[middle].pc < pc)
            lo = middle + 1;
        else
            hi = middle;
    }
    return lo < p->ninline && p->inline_sites[lo].pc == pc ? &p->inline_sites[lo] : NULL;
}

/* Where an error in the inlined frame f is shown in its caller. A null receiver substituted for a
 * parameter points at the argument: its source offset. Arithmetic and explicit throws instead point
 * at the whole inline call: -1. */
static int find_receiver_argument(const VM *vm, const Frame *f, const InlineSite *site) {
    if (!site->nargs || f->pc == f->p->code)
        return -1;
    Insn in = f->pc[-1];
    int reg;
    switch (in.op) {
    case I_GETI:
    case I_GETF:
    case I_LEN:
        reg = in.u.r.b;
        break;
    case I_SETI:
    case I_SETF:
    case I_SOME:
        reg = in.a;
        break;
    default:
        return -1;
    }
    int arg = reg - (f->p->is_method ? 1 : 0);
    if (arg < 0 || arg >= site->nargs || reg >= f->p->nargs ||
        vm->stack->slots[f->base + reg].t != V_NULL)
        return -1;
    return site->args[arg];
}

/* Keeps the frames for a stack trace, and for the uncaught report the innermost one with a source.
 * This has to happen before unwinding takes them away. Does nothing for an exception that was
 * recorded already and only passes through a native. */
static void record_trace(VM *vm) {
    if (vm->noted)
        return;
    vm->noted = true;
    vm->ntrace = 0;
    vm->exc_file = NULL;
    if (vm->ctrace < vm->nframes) {
        int cap = vm->nframes * 2;
        vm->trace = mem_realloc(&vm->mem, vm->trace, sizeof *vm->trace * (size_t)cap);
        vm->ctrace = cap;
    }

    bool first = true;
    int forwarded = -1; /* the offset that an inlined frame has for the caller it belongs to */
    for (int i = vm->nframes - 1; i >= 0; i--) {
        Frame *f = &vm->frames[i];
        const InlineSite *site = find_inline_site(vm, i);
        if (site) {
            forwarded = i == vm->nframes - 1 ? find_receiver_argument(vm, f, site) : -1;
            continue;
        }
        int offset = forwarded;
        forwarded = -1;
        if (f->p->hidden && first)
            vm->exc_native = true;
        if (!f->p->file || !f->p->code || f->p->hidden)
            continue;

        int pc = (int)(f->pc - f->p->code) - 1;
        if (offset < 0)
            offset = f->p->pos[pc < 0 ? 0 : pc];
        vm->trace[vm->ntrace].p = f->p;
        vm->trace[vm->ntrace].at = i;
        int end = f->p->ends ? f->p->ends[pc < 0 ? 0 : pc] : offset;
        vm->trace[vm->ntrace].end = end < offset ? offset : end;
        vm->trace[vm->ntrace++].pos = offset;
        if (!first)
            continue;
        first = false;
        vm->exc_file = f->p->file;
        vm->exc_at = offset;
    }
}

/* What frame i of a compile time program is doing; false for one that a trace leaves out. */
bool vm_span(const VM *vm, int i, Pos *at) {
    const Frame *f = &vm->frames[i];
    if (!f->p->spans || f->p->hidden || find_inline_site(vm, i))
        return false;
    *at = f->p->spans[f->pc == f->p->code ? 0 : f->pc - f->p->code - 1];
    return at->f != NULL;
}

/* The library's own frames in front of the place that asks for a call stack, and the constructor of
 * the exception `skip` that is being made. slot0 is register 0 of the frame. */
static bool is_leading_frame(const Proto *p, Value slot0, Value skip) {
    const char *path = p->file->path;
    if (p->file->is_std && (strstr(path, "haxe/CallStack.hx") || strstr(path, "haxe/Exception.hx")))
        return true;
    return skip.t == V_OBJ && !strcmp(p->name->s, "new") && slot0.t == V_OBJ &&
           slot0.u.o == skip.u.o;
}

/* haxe.NativeStackTrace.frames(thrown, skip): six elements for every frame, innermost first. With
 * thrown they are those of the last exception down to where it was caught, otherwise those running
 * now, without the leading ones. */
bool vm_frames(VM *vm, Value *a, int n, Value *ret) {
    (void)n;
    bool thrown = a[0].t == V_BOOL && a[0].u.i, leading = true;
    int count = thrown ? vm->ntrace : vm->nframes;
    Arr *r = arr_new(vm, 0);
    ROOT(vm, OBJV(r));
    StackBlock *block = vm->stack;
    for (int k = 0; k < count; k++) {
        const Proto *p;
        int offset;
        if (thrown) {
            const struct TraceItem *item = &vm->trace[k];
            if (item->at < vm->caught_at)
                break;
            p = item->p;
            offset = item->pos;
        } else {
            int i = vm->nframes - 1 - k;
            while (i < block->first)
                block = block->prev;
            if (find_inline_site(vm, i))
                continue;
            const Frame *f = &vm->frames[i];
            p = f->p;
            if (!p->file || !p->code || p->hidden)
                continue;
            if (leading && is_leading_frame(p, block->slots[f->base], a[1]))
                continue;
            leading = false;
            offset = p->pos[f->pc == p->code ? 0 : (int)(f->pc - p->code) - 1];
        }
        arr_push(vm, r, OBJV(str_new(vm, p->cls, strlen(p->cls))));
        arr_push(vm, r, OBJV(str_new(vm, p->name->s, p->name->len)));
        arr_push(vm, r, INTV(p->local));
        arr_push(vm, r, OBJV(str_new(vm, p->file->path, strlen(p->file->path))));
        arr_push(vm, r, INTV(src_line(p->file, offset)));
        arr_push(vm, r, INTV(offset - src_line_start(p->file, offset) + 1));
    }
    vm->ntemps--;
    *ret = OBJV(r);
    return true;
}

/* ---- the interpreter loop ----
 *
 * run() keeps the state of the top frame in locals:
 *     fr  the frame itself, in vm->frames
 *     pc  the next instruction; fr->pc is older while the loop runs
 *     r   register 0 of the frame, in the top stack block
 *     p   the function of the frame
 * Whatever may call back into the program, throw, or look at the frames needs fr->pc to be current,
 * and it may move vm->frames. Stack blocks and bytecode never move, so r, p and pc survive a nested
 * call that has returned. That gives three rules:
 *     SAVE   before such a call: stores pc in the frame.
 *     CHECK  around a call that reports failure: SAVE, go to `thrown` on false, then take a new fr.
 *     LOAD   when another frame is on top, or after a native that may have switched threads: takes
 *            all four again. It needs a preceding SAVE, or the pc that unwinding has set.
 * Registers are addressed as R(i). A Value that lives only in a C local is not a root: it has to be
 * in a register, or in vm->temps, before a safe point (maybe_gc, vm_room, any call of program
 * code).
 *
 * Call windows: the arguments of a call lie in consecutive registers of the caller, and the frame
 * of the callee starts right there, so its register 0 is the first argument (the receiver, for a
 * method). The result goes to the first register of the window, or one below it for a function
 * value (RES_SHIFT), whose place the function itself has taken.
 *
 * Calls, I_JMP and taken I_JT count steps. Other branches count when they loop back. */

#define R(i) (r[i])
#define SAVE() (fr->pc = pc)
#define LOAD()                                                                                     \
    do {                                                                                           \
        fr = &vm->frames[vm->nframes - 1];                                                         \
        pc = fr->pc;                                                                               \
        r = vm->stack->slots + fr->base;                                                           \
        p = fr->p;                                                                                 \
    } while (0)
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        SAVE();                                                                                    \
        if (!(x))                                                                                  \
            goto thrown;                                                                           \
        fr = &vm->frames[vm->nframes - 1];                                                         \
    } while (0)

/* A few frequent instruction pairs can go straight to the next case. The verifier
 * requires a terminating instruction, so reading the successor of a fall-through
 * instruction is safe. Consume it exactly as the main loop would, including for
 * diagnostics and step limits. Other control flow can still enter either case. */
#define FOLLOW(opcode, target)                                                                     \
    do {                                                                                           \
        if (pc->op == (opcode)) {                                                                  \
            in = *pc++;                                                                            \
            goto target;                                                                           \
        }                                                                                          \
    } while (0)

/* Results go to the register in halves, see Value. x is evaluated before the register is written,
 * so it may read the same register. */
#define SET_INT(v, x)                                                                              \
    do {                                                                                           \
        int32_t x_ = (x);                                                                          \
        Value *d_ = (v);                                                                           \
        d_->t = V_INT;                                                                             \
        d_->u.w.i = x_;                                                                            \
        d_->u.w.pad = 0;                                                                           \
    } while (0)
#define SET_BOOL(v, x)                                                                             \
    do {                                                                                           \
        bool x_ = (x);                                                                             \
        Value *d_ = (v);                                                                           \
        d_->t = V_BOOL;                                                                            \
        d_->u.w.i = x_;                                                                            \
        d_->u.w.pad = 0;                                                                           \
    } while (0)
#define SET_FLOAT(v, x)                                                                            \
    do {                                                                                           \
        double x_ = (x);                                                                           \
        Value *d_ = (v);                                                                           \
        d_->t = V_FLOAT;                                                                           \
        d_->u.f = x_;                                                                              \
    } while (0)

/* Bodies of the arithmetic cases. Each is a block that ends every path with `break`, so a case that
 * uses one needs no break of its own. x and y in EXPR are the operands as unsigned ints: that way
 * overflow wraps instead of being undefined. */

/* Anything but the fast combinations: mixed numbers, strings, and errors. Only I_ADD can have made
 * a string, so only that needs a safe point. */
#define ARITH_SLOW(OPC, B)                                                                         \
    {                                                                                              \
        Value o = NULLV;                                                                           \
        CHECK(arith(vm, OPC, R(in.u.r.b), B, &o));                                                 \
        R(in.a) = o;                                                                               \
        if (OPC == I_ADD)                                                                          \
            maybe_gc(vm);                                                                          \
        break;                                                                                     \
    }
/* a = b op c for ints */
#define ARITH(OPC, EXPR)                                                                           \
    {                                                                                              \
        const Value *a = &R(in.u.r.b), *b = &R(in.u.r.c);                                          \
        if (a->t == V_INT && b->t == V_INT) {                                                      \
            uint32_t x = (uint32_t)a->u.i, y = (uint32_t)b->u.i;                                   \
            SET_INT(&R(in.a), (int32_t)(EXPR));                                                    \
            break;                                                                                 \
        }                                                                                          \
        ARITH_SLOW(OPC, *b)                                                                        \
    }
/* a = b op c for ints and floats */
#define ARITH_F(OPC, OP)                                                                           \
    {                                                                                              \
        const Value *a = &R(in.u.r.b), *b = &R(in.u.r.c);                                          \
        if (a->t == V_INT && b->t == V_INT) {                                                      \
            SET_INT(&R(in.a), (int32_t)((uint32_t)a->u.i OP (uint32_t)b->u.i));                    \
            break;                                                                                 \
        }                                                                                          \
        if (a->t == V_FLOAT && b->t == V_FLOAT) {                                                  \
            SET_FLOAT(&R(in.a), a->u.f OP b->u.f);                                                 \
            break;                                                                                 \
        }                                                                                          \
        if (numeric(*a) && numeric(*b)) {                                                          \
            SET_FLOAT(&R(in.a), num(*a) OP num(*b));                                               \
            break;                                                                                 \
        }                                                                                          \
        ARITH_SLOW(OPC, *b)                                                                        \
    }
/* a = b op the int c; ARITH_NF has FLOAT_N for a float b in addition */
#define ARITH_N(OPC, EXPR) ARITH_NF(OPC, EXPR, )
#define ARITH_NF(OPC, EXPR, FLOAT)                                                                 \
    {                                                                                              \
        const Value *a = &R(in.u.r.b);                                                             \
        uint32_t y = in.u.r.c;                                                                     \
        if (a->t == V_INT) {                                                                       \
            uint32_t x = (uint32_t)a->u.i;                                                         \
            SET_INT(&R(in.a), (int32_t)(EXPR));                                                    \
            break;                                                                                 \
        }                                                                                          \
        FLOAT                                                                                      \
        ARITH_SLOW(OPC, INTV((int32_t)y))                                                          \
    }
#define FLOAT_N(OP)                                                                                \
    if (a->t == V_FLOAT) {                                                                         \
        SET_FLOAT(&R(in.a), a->u.f OP y);                                                          \
        break;                                                                                     \
    }
/* a = b op consts[c], a float */
#define ARITH_K(OPC, OP)                                                                           \
    {                                                                                              \
        const Value *a = &R(in.u.r.b), *b = &vm->pr.consts.v[in.u.r.c];                            \
        if (a->t == V_FLOAT) {                                                                     \
            SET_FLOAT(&R(in.a), a->u.f OP b->u.f);                                                 \
            break;                                                                                 \
        }                                                                                          \
        if (a->t == V_INT) {                                                                       \
            SET_FLOAT(&R(in.a), a->u.i OP b->u.f);                                                 \
            break;                                                                                 \
        }                                                                                          \
        ARITH_SLOW(OPC, *b)                                                                        \
    }
/* An arithmetic shift of the bits in an unsigned int: >> on a negative int is up to the
 * compiler. */
#define SHR(x, y) ((x) >> 31 ? ~(~(x) >> ((y) & 31)) : (x) >> ((y) & 31))

/* Bodies of the comparisons. Values that have no order compare as false with every operator. */
#define COMPARE(OP)                                                                                \
    {                                                                                              \
        Value a = R(in.u.r.b), b = R(in.u.r.c);                                                    \
        if (a.t == V_INT && b.t == V_INT) {                                                        \
            SET_BOOL(&R(in.a), a.u.i OP b.u.i);                                                    \
            break;                                                                                 \
        }                                                                                          \
        bool ok;                                                                                   \
        int k = val_cmp(a, b, &ok);                                                                \
        SET_BOOL(&R(in.a), ok && k OP 0);                                                          \
        break;                                                                                     \
    }
/* A comparison that is followed by a jump carries that jump out itself: pc points at it. JUMP_T is
 * the I_JT, which counts a step when it is taken, JUMP_F the I_JF. */
#define JUMP_T(COND)                                                                               \
    {                                                                                              \
        if (!(COND)) {                                                                             \
            pc++;                                                                                  \
            break;                                                                                 \
        }                                                                                          \
        in = *pc++;                                                                                \
        if (++vm->steps > vm->max_steps)                                                           \
            CHECK(throw_out_of_steps(vm));                                                         \
        pc = p->code + in.u.d;                                                                     \
        break;                                                                                     \
    }
#define JUMP_F(COND)                                                                               \
    {                                                                                              \
        if (COND) {                                                                                \
            pc++;                                                                                  \
            break;                                                                                 \
        }                                                                                          \
        in = *pc++;                                                                                \
        goto branch;                                                                               \
    }
/* b op c: EQUAL_J for == and !=, COMPARE_J for the order */
#define EQUAL_J(OP, JUMP)                                                                          \
    {                                                                                              \
        const Value *a = &R(in.u.r.b), *b = &R(in.u.r.c);                                          \
        if (a->t == V_INT && b->t == V_INT)                                                        \
            JUMP(a->u.i OP b->u.i)                                                                 \
        JUMP(val_eq(*a, *b) OP true)                                                               \
    }
#define COMPARE_J(OP, JUMP)                                                                        \
    {                                                                                              \
        const Value *a = &R(in.u.r.b), *b = &R(in.u.r.c);                                          \
        if (a->t == V_INT && b->t == V_INT)                                                        \
            JUMP(a->u.i OP b->u.i)                                                                 \
        if (a->t == V_FLOAT && b->t == V_FLOAT)                                                    \
            JUMP(a->u.f OP b->u.f)                                                                 \
        bool ok;                                                                                   \
        int k = val_cmp(*a, *b, &ok);                                                              \
        JUMP(ok && k OP 0)                                                                         \
    }
/* a op the int d */
#define EQUAL_NJ(OP, JUMP)                                                                         \
    {                                                                                              \
        const Value *a = &R(in.a);                                                                 \
        if (a->t == V_INT)                                                                         \
            JUMP(a->u.i OP in.u.d)                                                                 \
        if (a->t == V_FLOAT)                                                                       \
            JUMP(a->u.f OP in.u.d)                                                                 \
        JUMP(val_eq(*a, INTV(in.u.d)) OP true)                                                     \
    }
#define COMPARE_NJ(OP, JUMP)                                                                       \
    {                                                                                              \
        const Value *a = &R(in.a);                                                                 \
        if (a->t == V_INT)                                                                         \
            JUMP(a->u.i OP in.u.d)                                                                 \
        if (a->t == V_FLOAT)                                                                       \
            JUMP(a->u.f OP in.u.d)                                                                 \
        bool ok;                                                                                   \
        int k = val_cmp(*a, INTV(in.u.d), &ok);                                                    \
        JUMP(ok && k OP 0)                                                                         \
    }

/* Where the table in front of pc leads for v: to the jump of its entry, or to the one behind the
 * table when v is of the right kind but not in it. A value of another kind goes on behind that
 * jump, with the tests one by one. Only leads forward and counts no step. */
static Insn *find_table_target(VM *vm, const Proto *p, Insn *pc, Value v) {
    const Insn in = pc[-1];
    uint32_t n = in.u.r.c, k;
    if (in.op == I_TABI) {
        if (v.t != V_INT)
            return pc + n + 1;
        /* unsigned, so that ints below the first one end up behind the table as well */
        k = (uint32_t)v.u.w.i - (uint32_t)(int16_t)in.u.r.b;
    } else if (in.op == I_TABE) {
        if (!is_obj(v, O_ENUM) || AS(EnumV, v)->c->en != vm->pr.ctors.v[in.u.r.b]->en)
            return pc + n + 1;
        k = (uint32_t)AS(EnumV, v)->c->index;
    } else {
        /* I_TABS: a hash table of pairs; the verifier has seen to it that a search ends at an
         * I_NOP */
        const uint32_t cap = 1u << in.u.r.b;
        n = 2 * cap;
        if (!is_obj(v, O_STR) || AS(Str, v)->len > TABLE_TEXT)
            return pc + n + 1;
        Str *s = AS(Str, v);
        for (k = str_hash(s) & (cap - 1); pc[2 * k].op != I_NOP; k = (k + 1) & (cap - 1)) {
            const Str *q = AS(Str, vm->pr.consts.v[pc[2 * k].u.d]);
            if (q == s || (q->len == s->len && !memcmp(q->s, s->s, s->len)))
                break;
        }
        k = pc[2 * k].op == I_NOP ? n : 2 * k + 1;
    }
    return p->code + pc[k < n ? k : n].u.d;
}

/* ORDER OP
 *
 * Runs the top frame until the frame that was entered from C returns (true, with its value in
 * *result unless that is NULL) or an exception leaves it (false, with the value in vm->exc). It
 * also gives true when the program ends (vm->exiting) or the thread gives its turn away
 * (vm->leaving); callers have to look at those first. Calls between functions of the program stay
 * inside this loop. */
static bool run(VM *vm, Value *result) {
    Frame *fr;
    Insn *pc;
    Value *r;
    Proto *p;
    /* what `call` below is to enter; set right before every goto call */
    Proto *callee;
    FuncO *closure;  /* the function value, NULL for a method */
    int window;      /* the register of its first argument */
    int nargs;       /* how many the caller supplies, receiver included */
    int result_mode; /* RES_* for the new frame */
    LOAD();
    for (;;) {
        Insn in = *pc++;
        /* The mask leaves 128 values, and every one of them has a case: the compiler can then jump
         * through its table without a range check. The verifier refuses opcodes from I_COUNT on, so
         * the filler cases never run; one that a new opcode has pushed past the mask matches
         * nothing. */
        _Static_assert(I_COUNT <= 128 && I_COUNT + 21 >= 127, "every masked opcode needs a case");
        switch (in.op & 127u) {
        case I_NOP:
        case I_COUNT: case I_COUNT + 1: case I_COUNT + 2: case I_COUNT + 3:
        case I_COUNT + 4: case I_COUNT + 5: case I_COUNT + 6: case I_COUNT + 7:
        case I_COUNT + 8: case I_COUNT + 9: case I_COUNT + 10: case I_COUNT + 11:
        case I_COUNT + 12: case I_COUNT + 13: case I_COUNT + 14: case I_COUNT + 15:
        case I_COUNT + 16: case I_COUNT + 17: case I_COUNT + 18: case I_COUNT + 19:
        case I_COUNT + 20: case I_COUNT + 21:
            break;

        /* -- constants and copies -- */
        case I_K:
            R(in.a) = vm->pr.consts.v[in.u.d];
            break;
        case I_INT:
            SET_INT(&R(in.a), in.u.d);
            break;
        case I_NULL:
            R(in.a) = NULLV;
            break;
        case I_BOOL:
            SET_BOOL(&R(in.a), in.u.r.b);
            FOLLOW(I_SETI, write_element);
            break;
        case I_MOVE:
            R(in.a) = R(in.u.r.b);
            FOLLOW(I_ADDI, add_small);
            break;

        /* -- arithmetic: b op c; N: an int constant; K: a float constant -- */
        case I_ADD:
        plus: ARITH_F(I_ADD, +)
        case I_SUB:
        minus: ARITH_F(I_SUB, -)
        case I_MUL:
        multiply:
            if (R(in.u.r.b).t == V_FLOAT && R(in.u.r.c).t == V_FLOAT) {
                SET_FLOAT(&R(in.a), R(in.u.r.b).u.f * R(in.u.r.c).u.f);
                FOLLOW(I_MUL, multiply);
                FOLLOW(I_ADD, plus);
                FOLLOW(I_SUB, minus);
                break;
            }
            ARITH_F(I_MUL, *)
        case I_SHL: ARITH(I_SHL, x << (y & 31))
        case I_USHR: ARITH(I_USHR, x >> (y & 31))
        case I_AND: ARITH(I_AND, x & y)
        case I_OR: ARITH(I_OR, x | y)
        case I_XOR: ARITH(I_XOR, x ^ y)
        case I_SHR: ARITH(I_SHR, SHR(x, y))
        case I_ADDN: ARITH_NF(I_ADD, x + y, FLOAT_N(+))
        case I_SUBN:
            if (R(in.u.r.b).t == V_INT) {
                SET_INT(&R(in.a), (int32_t)((uint32_t)R(in.u.r.b).u.i - in.u.r.c));
                FOLLOW(I_CALLF, call_proto);
                break;
            }
            ARITH_NF(I_SUB, x - y, FLOAT_N(-))
        case I_MULN: ARITH_NF(I_MUL, x * y, FLOAT_N(*))
        case I_SHLN: ARITH_N(I_SHL, x << (y & 31))
        case I_USHRN: ARITH_N(I_USHR, x >> (y & 31))
        case I_ANDN: ARITH_N(I_AND, x & y)
        case I_ORN: ARITH_N(I_OR, x | y)
        case I_XORN: ARITH_N(I_XOR, x ^ y)
        case I_SHRN: ARITH_N(I_SHR, SHR(x, y))
        case I_ADDK: ARITH_K(I_ADD, +)
        case I_SUBK: ARITH_K(I_SUB, -)
        case I_MULK: ARITH_K(I_MUL, *)
        case I_DIVK: ARITH_K(I_DIV, /)
        case I_DIV: { /* a float, also for two ints */
            const Value *a = &R(in.u.r.b), *b = &R(in.u.r.c);
            if (a->t == V_FLOAT && b->t == V_FLOAT) {
                SET_FLOAT(&R(in.a), a->u.f / b->u.f);
                break;
            }
            if (numeric(*a) && numeric(*b)) {
                SET_FLOAT(&R(in.a), num(*a) / num(*b));
                break;
            }
            ARITH_SLOW(I_DIV, *b)
        }
        case I_MODN:
            if (R(in.u.r.b).t == V_INT && in.u.r.c) {
                SET_INT(&R(in.a), R(in.u.r.b).u.i % in.u.r.c);
                break;
            }
            /* fall through */
        case I_MOD: {
            Value a = R(in.u.r.b), b = in.op == I_MOD ? R(in.u.r.c) : INTV(in.u.r.c), o = NULLV;
            if (a.t == V_INT && b.t == V_INT) {
                if (b.u.i == 0)
                    o = FLOATV(named_nan());
                else
                    o = INTV(b.u.i == -1 ? 0 : a.u.i % b.u.i); /* INT32_MIN % -1 is undefined */
            } else
                CHECK(arith(vm, I_MOD, a, b, &o));
            R(in.a) = o;
            break;
        }

        /* -- comparisons that give a Bool -- */
        case I_EQ:
            SET_BOOL(&R(in.a), val_eq(R(in.u.r.b), R(in.u.r.c)));
            break;
        case I_NEQ:
            SET_BOOL(&R(in.a), !val_eq(R(in.u.r.b), R(in.u.r.c)));
            break;
        case I_LT: COMPARE(<)
        case I_LTE: COMPARE(<=)
        case I_GT: COMPARE(>)
        case I_GTE: COMPARE(>=)

        /* -- comparisons that carry out the jump behind them -- */
        case I_EQT: EQUAL_J(==, JUMP_T)
        case I_NEQT: EQUAL_J(!=, JUMP_T)
        case I_LTT:
        less_jump: COMPARE_J(<, JUMP_T)
        case I_LTET: COMPARE_J(<=, JUMP_T)
        case I_GTT: COMPARE_J(>, JUMP_T)
        case I_GTET: COMPARE_J(>=, JUMP_T)
        case I_EQNT: EQUAL_NJ(==, JUMP_T)
        case I_NEQNT: EQUAL_NJ(!=, JUMP_T)
        case I_LTNT: COMPARE_NJ(<, JUMP_T)
        case I_LTENT: COMPARE_NJ(<=, JUMP_T)
        case I_GTNT: COMPARE_NJ(>, JUMP_T)
        case I_GTENT: COMPARE_NJ(>=, JUMP_T)
        case I_EQF: EQUAL_J(==, JUMP_F)
        case I_NEQF: EQUAL_J(!=, JUMP_F)
        case I_LTF:
        less_exit: COMPARE_J(<, JUMP_F)
        case I_LTEF: COMPARE_J(<=, JUMP_F)
        case I_GTF: COMPARE_J(>, JUMP_F)
        case I_GTEF: COMPARE_J(>=, JUMP_F)
        case I_EQNF: EQUAL_NJ(==, JUMP_F)
        case I_NEQNF: EQUAL_NJ(!=, JUMP_F)
        case I_LTNF: COMPARE_NJ(<, JUMP_F)
        case I_LTENF: COMPARE_NJ(<=, JUMP_F)
        case I_GTNF: COMPARE_NJ(>, JUMP_F)
        case I_GTENF: COMPARE_NJ(>=, JUMP_F)

        /* -- one operand -- */
        case I_ADDI:
        add_small: {
            Value a = R(in.u.r.b);
            int k = (int16_t)in.u.r.c;
            if (a.t == V_INT)
                SET_INT(&R(in.a), (int32_t)((uint32_t)a.u.i + (uint32_t)k));
            else if (a.t == V_FLOAT)
                SET_FLOAT(&R(in.a), a.u.f + k);
            else if (a.t == V_NULL && in.a == in.u.r.b && k > 0) /* ++ of a variable that is null */
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            else {
                Value o = NULLV;
                CHECK(arith(vm, k < 0 ? I_SUB : I_ADD, a, INTV(k < 0 ? -k : k), &o));
                R(in.a) = o;
            }
            break;
        }
        case I_NEG: {
            Value a = R(in.u.r.b);
            if (a.t == V_INT)
                R(in.a) = INTV((int32_t)(0u - (uint32_t)a.u.i));
            else if (a.t == V_FLOAT)
                R(in.a) = FLOATV(-a.u.f);
            else
                CHECK(vm_throw(vm, MSG_INVALID_OPERATION));
            break;
        }
        case I_NOT: {
            Value a = R(in.u.r.b);
            R(in.a) = BOOLV(a.t == V_NULL || (a.t == V_BOOL && !truthy(a)));
            break;
        }
        case I_BNOT: {
            Value a = R(in.u.r.b);
            if (a.t == V_FLOAT) {
                R(in.a) = FLOATV(-1 - a.u.f);
                break;
            }
            if (a.t != V_INT)
                CHECK(throw_invalid_operation(vm, INTV(-1), "-", a));
            R(in.a) = INTV((int32_t)~(uint32_t)a.u.i);
            break;
        }
        case I_SOME:
            if (R(in.a).t == V_NULL)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            break;
        case I_LEN: { /* of an array only */
            Value o = R(in.u.r.b);
            if (!is_obj(o, O_ARR))
                CHECK(throw_not_array(vm, o));
            R(in.a) = INTV(AS(Arr, o)->n);
            FOLLOW(I_LTT, less_jump);
            break;
        }

        /* -- jumps -- */
        case I_JMP:
            if (++vm->steps > vm->max_steps)
                CHECK(throw_out_of_steps(vm));
            pc = p->code + in.u.d;
            FOLLOW(I_RET, return_value);
            break;
        case I_JT:
            if (truthy(R(in.a))) {
                if (++vm->steps > vm->max_steps)
                    CHECK(throw_out_of_steps(vm));
                pc = p->code + in.u.d;
            }
            break;
        case I_JF:
            if (!truthy(R(in.a)))
                goto branch;
            break;
        case I_JNULL:
            if (R(in.a).t == V_NULL)
                goto branch;
            break;
        case I_JNNULL:
            if (R(in.a).t != V_NULL)
                goto branch;
            break;

        /* -- fields, statics and elements -- */
        case I_GETF:
        read_field: {
            Value o = R(in.u.r.b);
            Site *site = &p->sites[in.u.r.c];
            if (o.t == V_OBJ) {
                if (o.u.o->kind == O_INST) {
                    Inst *inst = AS(Inst, o);
                    if (inst->cls == site->cls) {
                        R(in.a) = inst->f[site->idx];
                        FOLLOW(I_GETF, read_field);
                        break;
                    }
                    Entry *e = table_get(&inst->cls->inst, site->name);
                    if (e && e->kind == E_FIELD_) {
                        site->cls = inst->cls;
                        site->idx = e->idx;
                        R(in.a) = inst->f[e->idx];
                        break;
                    }
                } else if (o.u.o->kind == O_ANON && !site->want) {
                    AnonO *s = AS(AnonO, o);
                    if (site->idx >= 0 && site->idx < s->n && s->k[site->idx] == site->name) {
                        R(in.a) = s->v[site->idx];
                        break;
                    }
                    for (int i = 0; i < s->n; i++) {
                        if (s->k[i] == site->name) {
                            if (!site->cls) /* otherwise idx is a slot of that class */
                                site->idx = i;
                            R(in.a) = s->v[i];
                            goto next;
                        }
                    }
                } else if (o.u.o->kind == O_ARR && site->name == vm->a_length) {
                    R(in.a) = INTV(AS(Arr, o)->n);
                    break;
                }
            }
            Value out;
            if (o.t == V_NULL && site->nul == NUL_ACCESS)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            if (site->want && o.t != V_NULL && !has_wanted_kind(o, site->want))
                CHECK(throw_unexpected(vm, o, site->want));
            if (o.t != V_NULL || site->nul != NUL_READS_NULL)
                CHECK(vm_get_field(vm, o, site->name, &out));
            else
                out = NULLV;
            R(in.a) = out;
            maybe_gc(vm); /* a method taken from an object is a new function value */
            break;
        }
        case I_SETF: {
            Value o = R(in.a);
            Site *site = &p->sites[in.u.r.c];
            if (is_obj(o, O_INST)) {
                Inst *inst = AS(Inst, o);
                if (inst->cls == site->cls) {
                    inst->f[site->idx] = R(in.u.r.b);
                    break;
                }
                Entry *e = table_get(&inst->cls->inst, site->name);
                if (e && e->kind == E_FIELD_) {
                    site->cls = inst->cls;
                    site->idx = e->idx;
                    inst->f[e->idx] = R(in.u.r.b);
                    break;
                }
            }
            if (o.t == V_NULL && site->nul != NUL_FIELD)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            if (site->want && o.t != V_NULL && !has_wanted_kind(o, site->want))
                CHECK(throw_unexpected(vm, o, site->want));
            CHECK(vm_set_field(vm, o, site->name, R(in.u.r.b)));
            break;
        }
        case I_GETS:
            R(in.a) = vm->pr.globals[in.u.d];
            break;
        case I_SETS:
            vm->pr.globals[in.u.d] = R(in.a);
            break;
        case I_GETI: {
            const Value *op = &R(in.u.r.b), *kp = &R(in.u.r.c);
            /* unsigned, so that a negative index is out of range, too */
            if (is_obj(*op, O_ARR) && kp->t == V_INT &&
                (uint32_t)kp->u.i < (uint32_t)AS(Arr, *op)->n) {
                R(in.a) = arr_get(AS(Arr, *op), (size_t)kp->u.i);
                FOLLOW(I_LTF, less_exit);
                FOLLOW(I_ADDI, add_small);
                break;
            }
            Value o = *op, k = *kp;
            if (is_obj(o, O_ARR)) {
                Arr *a = AS(Arr, o);
                if (k.t == V_NULL)
                    CHECK(vm_throw(vm, MSG_NULL_ACCESS));
                if (k.t != V_INT && k.t != V_FLOAT)
                    CHECK(throw_unexpected(vm, k, "int"));
                int i = k.t == V_INT ? k.u.i : hx_f2i(k.u.f);
                R(in.a) = i >= 0 && i < a->n ? arr_get(a, (size_t)i) : NULLV;
                break;
            }
            if (o.t == V_NULL)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            CHECK(throw_not_array(vm, o));
            break;
        }
        case I_SETI:
        write_element: {
            const Value *op = &R(in.a), *kp = &R(in.u.r.b);
            if (is_obj(*op, O_ARR) && kp->t == V_INT &&
                (uint32_t)kp->u.i < (uint32_t)AS(Arr, *op)->n &&
                arr_store(AS(Arr, *op), (size_t)kp->u.i, R(in.u.r.c))) {
                break;
            }
            Value o = *op, k = *kp;
            if (is_obj(o, O_ARR)) {
                Arr *a = AS(Arr, o);
                if (k.t == V_NULL)
                    CHECK(vm_throw(vm, MSG_NULL_ACCESS));
                if (k.t != V_INT && k.t != V_FLOAT)
                    CHECK(throw_unexpected(vm, k, "int"));
                int i = k.t == V_INT ? k.u.i : hx_f2i(k.u.f);
                if (i < 0)
                    CHECK(vm_throw(vm, "Negative %s index: %d",
                                   a->h.flag == ARR_VECTOR ? "vector" : "array", i));
                if (arr_tag(a)) {
                    SAVE();
                    arr_unpack(vm, a);
                }
                if (i >= a->n) {
                    if (a->h.flag == ARR_VECTOR)
                        break; /* a vector keeps its size */
                    if (i == INT32_MAX)
                        mem_oom(&vm->mem);
                    if (i >= a->cap) {
                        SAVE();
                        vm_room(vm, ((size_t)i + 1) * 2 * sizeof(Value));
                    }
                    arr_reserve(vm, a, i + 1);
                    while (a->n <= i)
                        a->v[a->n++] = NULLV;
                }
                a->v[i] = R(in.u.r.c);
                break;
            }
            if (o.t == V_NULL)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            CHECK(throw_not_array(vm, o));
            break;
        }

        /* -- new structures, arrays, closures and cells -- */
        case I_OBJ: {
            Shape *shape = &vm->pr.shapes.v[in.u.r.c];
            AnonO *o = anon_new(vm, shape->n);
            for (int i = 0; i < shape->n; i++) {
                o->k[i] = shape->names[i];
                o->v[i] = R(in.u.r.b + i);
            }
            o->n = shape->n;
            R(in.a) = OBJV(o);
            SAVE();
            maybe_gc(vm);
            break;
        }
        case I_ARR: {
            Arr *a = arr_new(vm, in.u.r.c);
            for (int i = 0; i < in.u.r.c; i++)
                a->v[i] = R(in.u.r.b + i);
            a->n = in.u.r.c;
            R(in.a) = OBJV(a);
            SAVE();
            maybe_gc(vm);
            break;
        }
        case I_PUSH:
            arr_push(vm, AS(Arr, R(in.a)), R(in.u.r.b));
            break;
        case I_CLOSURE: {
            Proto *made = vm->pr.protos.v[in.u.d];
            if (made->swap) {
                R(in.a) = vm->swaps[made->swap - 1];
                break;
            }
            FuncO *f = func_new(vm, made, made->ncap);
            for (int i = 0; i < made->ncap; i++) {
                const CapDesc *cap = &made->caps[i];
                f->cap[i] = cap->up ? fr->fn->cap[cap->idx] : R(cap->idx);
            }
            R(in.a) = OBJV(f);
            SAVE();
            maybe_gc(vm);
            break;
        }
        case I_GETUP:
            R(in.a) = fr->fn->cap[in.u.r.b];
            break;
        case I_CELL: {
            Cell *cell = (Cell *)vm_alloc(vm, sizeof *cell, O_CELL);
            cell->v = R(in.u.r.b);
            R(in.a) = OBJV(cell);
            break;
        }
        case I_CGET:
            R(in.a) = AS(Cell, R(in.u.r.b))->v;
            break;
        case I_CSET:
            AS(Cell, R(in.a))->v = R(in.u.r.b);
            break;

        /* -- entries of maps; what is not an ordinary map with an ordinary key is called -- */
        case I_MAPGET: case I_MAPSET: case I_MAPHAS: case I_MAPPUT: {
            Value *w = &R(in.a);
            MapO *m;
            uint64_t steps = vm->steps;
            if (is_obj(w[0], O_MAP) && vm->pr.protos.v[in.u.r.c]->map_op) { /* not swapped */
                m = AS(MapO, w[0]);
            } else if (is_obj(w[0], O_INST) && AS(Inst, w[0])->cls->plain_map &&
                       is_obj(AS(Inst, w[0])->f[0], O_MAP)) {
                /* This stands for two calls with a frame and one of a native, which has none. */
                steps += 2;
                if (steps > vm->max_steps || vm->nframes + 2 > vm->max_frames)
                    goto call_proto;
                m = AS(MapO, AS(Inst, w[0])->f[0]);
            } else {
                goto call_proto;
            }
            const int at = map_index(m, w[1]);
            if (at == MAP_ODD_KEY)
                goto call_proto;
            vm->steps = steps;
            if (in.op == I_MAPGET) {
                w[0] = at >= 0 ? m->e[at].v : NULLV;
                break;
            }
            if (in.op == I_MAPHAS) {
                SET_BOOL(&w[0], at >= 0);
                break;
            }
            SAVE(); /* growing may run out of memory */
            if (at >= 0)
                m->e[at].v = w[2];
            else
                map_put(vm, m, w[1], w[2]);
            w[0] = in.op == I_MAPPUT ? w[2] : NULLV;
            maybe_gc(vm);
            break;
        }

        /* -- calls --
         * Bytecode goes on at `call`; natives run here, on the registers of the window. After a
         * native, Sys.exit ends the loop at once, but a thread that gives its turn away needs its
         * result stored first, because it goes on behind this instruction. */
        call_proto:
        case I_CALLF: {
            callee = vm->pr.protos.v[in.u.r.c];
            SAVE();
            if (callee->code) {
                closure = NULL;
                window = in.a;
                nargs = in.u.r.b;
                result_mode = 0;
                goto call;
            }
            Value out;
            if (!call_native(vm, callee, &R(in.a), in.u.r.b, &out))
                goto thrown;
            if (vm->exiting)
                return true;
            LOAD();
            R(in.a) = out;
            if (vm->leaving)
                return true;
            maybe_gc(vm);
            break;
        }
        case I_CALLM: {
            Value o = R(in.a);
            Site *site = &p->sites[in.u.r.c];
            Class *cls = is_obj(o, O_INST) ? AS(Inst, o)->cls : class_of(vm, o);
            /* Array calls inside Vector operate on the backing storage. */
            if (cls && cls == vm->pr.c_vector && site->want && !strcmp(site->want, "array"))
                cls = vm->pr.c_array;
            callee = NULL;
            SAVE();
            if (cls) {
                if (site->cls == cls)
                    callee = site->p;
                else if (cls->last_method_name == site->name)
                    callee = cls->last_method;
                else {
                    Entry *e = table_get(&cls->inst, site->name);
                    if (e && e->kind == E_METHOD) {
                        cls->last_method_name = site->name;
                        cls->last_method = e->p;
                        site->cls = cls;
                        site->p = e->p;
                        callee = e->p;
                    }
                }
            }
            if (callee) {
                if (callee->code) {
                    closure = NULL;
                    window = in.a;
                    nargs = in.u.r.b + 1;
                    result_mode = 0;
                    goto call;
                }
                /* Exact Array.push with space left cannot allocate or call out. Use
                 * the real native for growth, missing arguments and other receivers. */
                if (callee->native == native_array_push && !callee->swap && in.u.r.b == 1 &&
                    callee->nargs == 2 && is_obj(o, O_ARR)) {
                    Arr *a = AS(Arr, o);
                    if (a->n < a->cap && arr_store(a, (size_t)a->n, R(in.a + 1))) {
                        a->n++;
                        R(in.a) = INTV(a->n);
                        maybe_gc(vm);
                        break;
                    }
                }
                Value out;
                if (!call_native(vm, callee, &R(in.a), in.u.r.b + 1, &out))
                    goto thrown;
                if (vm->exiting)
                    return true;
                LOAD();
                R(in.a) = out;
                if (vm->leaving)
                    return true;
                maybe_gc(vm);
                break;
            }
            if (o.t == V_NULL) {
                vm_throw(vm, MSG_NULL_ACCESS);
                goto thrown;
            }
            if (site->want && !has_wanted_kind(o, site->want)) {
                vm_unexpected(vm, o, site->want);
                goto thrown;
            }
            Value member;
            if (!vm_get_field(vm, o, site->name, &member))
                goto thrown;
            R(in.a) = member;
        }
        /* fall through: the member is a function value */
        case I_CALL: {
            Value called = R(in.a);
            SAVE();
            if (!is_obj(called, O_FUNC)) {
                Str *s;
                if (to_str(vm, called, &s))
                    vm_throw(vm, MSG_CANNOT_CALL, s->s);
                goto thrown;
            }
            closure = AS(FuncO, called);
            window = in.a + 1;
            nargs = in.u.r.b;
            if (closure->bound) { /* the receiver takes the place of the function */
                R(in.a) = closure->self;
                window = in.a;
                nargs++;
            }
            callee = closure->p;
            if (callee->code) {
                result_mode = closure->bound ? 0 : RES_SHIFT;
                goto call;
            }
            Value out;
            if (!call_native(vm, callee, &R(window), nargs, &out))
                goto thrown;
            if (vm->exiting)
                return true;
            LOAD();
            R(in.a) = out;
            if (vm->leaving)
                return true;
            maybe_gc(vm);
            break;
        }
        case I_NEW: {
            Class *cls = vm->pr.classes.v[in.u.r.c];
            SAVE();
            R(in.a) = OBJV(inst_new(vm, cls));
            maybe_gc(vm);
            if (!cls->ctor)
                break;
            if (!cls->ctor->code) {
                Value out, self = R(in.a);
                if (!call_native(vm, cls->ctor, &R(in.a), in.u.r.b + 1, &out))
                    goto thrown;
                LOAD();
                R(in.a) = out.t == V_NULL ? self : out; /* a native may make the object itself */
                break;
            }
            callee = cls->ctor;
            closure = NULL;
            window = in.a;
            nargs = in.u.r.b + 1;
            result_mode = RES_KEEP;
            goto call;
        }
        case I_RET:
        return_value:
        case I_RETN: {
            const int res = fr->res;
            Value value = in.op == I_RET ? R(in.a) : NULLV;
            vm->nframes--;
            if (vm->nframes == vm->stack->first && vm->stack->prev) {
                /* The frame was the first of its block, so its window in the caller's block is only
                 * a copy and may have been cleared by GC. Restore the receiver for a constructor,
                 * or the result. */
                int at = vm->stack->origin - vm->stack->prev->origin;
                if (res & RES_KEEP)
                    value = r[0];
                pop_block(vm);
                if (!(res & RES_ENTRY))
                    vm->stack->slots[at - !!(res & RES_SHIFT)] = value;
            } else if (!(res & (RES_KEEP | RES_ENTRY))) /* a kept receiver is in place already */
                r[res & RES_SHIFT ? -1 : 0] = value;
            if (res & RES_ENTRY) {
                if (result)
                    *result = value;
                return true;
            }
            fr--;
            pc = fr->pc;
            r = vm->stack->slots + fr->base;
            p = fr->p;
            break;
        }
        case I_THROW: {
            Value v = R(in.a);
            SAVE();
            vm->exc = v;
            vm->noted = vm->exc_native = false;
            if (in.u.r.b) /* a caught value goes on: the trace stays that of the first throw */
                goto rethrown;
            goto thrown;
        }

        /* -- types and enum values -- */
        case I_IS:
            R(in.a) = BOOLV(val_is(vm, R(in.u.r.b), vm->pr.classes.v[in.u.r.c]));
            break;
        case I_CAST:
            if (R(in.a).t != V_NULL && !val_is(vm, R(in.a), vm->pr.classes.v[in.u.d]))
                CHECK(vm_throw(vm, "Class cast error"));
            break;
        case I_ENUMIS: {
            Value v = R(in.u.r.b);
            if (v.t == V_NULL)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            R(in.a) = BOOLV(is_obj(v, O_ENUM) && AS(EnumV, v)->c == vm->pr.ctors.v[in.u.r.c]);
            break;
        }
        case I_ENUMISN:
            R(in.a) = BOOLV(is_obj(R(in.u.r.b), O_ENUM) &&
                            AS(EnumV, R(in.u.r.b))->c == vm->pr.ctors.v[in.u.r.c]);
            break;
        case I_ENUMT:
        case I_ENUMF: {
            const Value *v = &R(in.u.r.b);
            if (v->t == V_NULL && !in.a)
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            bool same = is_obj(*v, O_ENUM) && AS(EnumV, *v)->c == vm->pr.ctors.v[in.u.r.c];
            if (in.op == I_ENUMF)
                JUMP_F(same)
            JUMP_T(same)
        }
        case I_ENUMP: {
            Value v = R(in.u.r.b);
            if (!is_obj(v, O_ENUM))
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            R(in.a) = in.u.r.c < AS(EnumV, v)->n ? AS(EnumV, v)->a[in.u.r.c] : NULLV;
            break;
        }
        case I_ENUMIX: {
            Value v = R(in.u.r.b);
            if (!is_obj(v, O_ENUM))
                CHECK(vm_throw(vm, MSG_NULL_ACCESS));
            R(in.a) = INTV(AS(EnumV, v)->c->index);
            break;
        }
        case I_MKENUM: {
            Ctor *ctor = vm->pr.ctors.v[in.u.r.c];
            if (!ctor->args) { /* one value for all, kept alive by the constructor */
                if (ctor->single.t == V_NULL) {
                    EnumV *e = (EnumV *)vm_alloc(vm, sizeof *e, O_ENUM);
                    e->c = ctor;
                    ctor->single = OBJV(e);
                }
                R(in.a) = ctor->single;
                break;
            }
            EnumV *e = (EnumV *)vm_alloc(vm, sizeof *e + (size_t)ctor->n * sizeof(Value), O_ENUM);
            e->c = ctor;
            e->n = ctor->n;
            for (int i = 0; i < ctor->n; i++)
                e->a[i] = i < in.u.r.b ? R(in.a + i) : NULLV;
            R(in.a) = OBJV(e);
            SAVE();
            maybe_gc(vm);
            break;
        }

        /* -- caught exceptions -- */
        case I_CATCH:
            R(in.a) = vm->exc;
            vm->exc = NULLV;
            vm->noted = false;
            vm->caught_at = vm->nframes - 1;
            while (find_inline_site(vm, vm->caught_at))
                vm->caught_at--;
            break;
        case I_STR: {
            /* view a caught value as haxe.Exception, or a ValueException as what it carries */
            Value v = R(in.a);
            if (!in.u.r.b) {
                vm_unwrap(vm, &v);
                R(in.a) = v;
                break;
            }
            CHECK(vm_wrap(vm, &v));
            LOAD();
            R(in.a) = v;
            break;
        }

        /* -- jumps through a table, see find_table_target -- */
        case I_TABI:
        case I_TABS:
        case I_TABE:
            pc = find_table_target(vm, p, pc, R(in.a));
            break;
        }
    next:
        continue;

    branch:
        /* Negating a loop condition can turn the back edge into I_JF, including a fused
         * comparison. pc already points past the jump, so a jump to itself also counts. */
        if (p->code + in.u.d < pc && ++vm->steps > vm->max_steps)
            CHECK(throw_out_of_steps(vm));
        pc = p->code + in.u.d;
        continue;

    call:
        /* Enter callee; pc is already saved. The test covers everything that may refuse the call or
         * need more room, so the ordinary call allocates nothing and only fills in missing
         * arguments. */
        window += fr->base;
        if (nargs > callee->nargs || vm->steps >= vm->max_steps || vm->nframes >= vm->max_frames ||
            vm->nframes == vm->cap_frames || window + callee->nregs + 64 > vm->stack->safe) {
            if (!prepare_call(vm, callee, &window, nargs, true))
                goto thrown;
            fr = &vm->frames[vm->nframes - 1];
        }
        vm->steps++;
        vm->nframes++;
        fr++;
        r = vm->stack->slots + window;
        for (; nargs < callee->nargs; nargs++)
            r[nargs] = NULLV;
        p = callee;
        pc = callee->code;
        *fr = (Frame){.p = callee, .fn = closure, .pc = pc, .base = window, .res = result_mode};
        continue;

    thrown:
        /* vm->exc is set and pc saved: keep the trace while the frames are still there */
        record_trace(vm);
    rethrown:
        if (!unwind_to_handler(vm))
            return false;
        LOAD();
    }
}

#undef FOLLOW

/* ---- start and end ---- */

/* Gives the thread whose stack is in place a turn. fresh: it has none yet and starts with fn. The
 * turn ends when the thread waits (*done false, its frames stay) or when it is over (*done true);
 * false is returned when an exception ended it. */
bool vm_resume(VM *vm, Value fn, bool fresh, bool *done) {
    if (fresh) {
        FuncO *f = AS(FuncO, fn);
        if (!f->p->code) {
            Value out, args[64];
            if (f->bound)
                args[0] = f->self;
            *done = true;
            return call_native(vm, f->p, args, f->bound ? 1 : 0, &out);
        }
        if (!push_entry_frame(vm, f->p, f, 0, NULL, 0, f->bound)) {
            *done = true;
            return false;
        }
    }
    vm->leaving = false;
    bool ok = run(vm, NULL);
    *done = !vm->leaving;
    vm->leaving = false;
    return ok;
}

/* The parts of a zeroed machine that are not zero; memory and names are ready already. */
void vm_init(VM *vm) {
    vm->stack_config = (StackConfig){STACK_INITIAL, STACK_VALUES, THREAD_VALUES, true};
    vm->max_frames = 10000;
    vm->max_steps = UINT64_MAX;
    vm->permissions = HXL_ALL_PERMISSIONS;
    vm->next_gc = GC_HEADROOM;
    buf_init(&vm->errs, &vm->mem);
    vm->a_length = atom(vm->at, "length");
    vm->a_toString = atom(vm->at, "toString");
    vm->a_message = atom(vm->at, "message");
    vm->a_value = atom(vm->at, "value");
}

/* End external ownership and release the headerless allocations. mem_free_all follows
 * immediately and settles the entire outstanding charge with the parent, if any. */
void vm_release(VM *vm) {
    threads_drop(vm);
    errs_flush(vm, true);
    buf_free(&vm->errs);
    files_close(vm);
    while (vm->heap) {
        Obj *o = vm->heap;
        vm->heap = o->next;
        if (o->kind == O_NATIVE)
            drop_native(vm, (NativeO *)o);
        else if (o->kind == O_PROCESS)
            os_close_process(o);
        if (o->size)
            free(o);
    }
}
