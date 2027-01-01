/* Replacing a program while its host keeps running.
 *
 * The host knows a machine by its address, so the running machine moves to a struct of its own
 * (`old`) and the candidate is built in the place of the original:
 *
 *     1. prepare_candidate: an empty machine with the settings and bindings of the running one
 *     2. hxl_compile and vm_start: the new program, with its static initializers run
 *     3. accept_candidate: the functions the host asks for, then copies of the state it names
 *     4. commit_candidate: ends the old machine; cannot fail
 *        or, after a failure in 1 to 3, restore_running: ends the candidate, moves the old one back
 *
 * Until 4 the running program is only read, so a failure leaves its state and references as they
 * were. What does change is the diagnostic, the values of the last exception kept for the host, and
 * the numbers for references that the candidate has used up. What the initializers of the candidate
 * have printed or done through host functions cannot be taken back. */
#include "driver.h"
#include "macro.h"

#include <stdlib.h>

/* Corrects the pointers of a machine into itself after its struct was copied to another address. */
static void fix_self_pointers(VM *vm) {
    mem_moved(&vm->mem);
    vm->at = &vm->atoms;
    vm->atoms.arena.mem = &vm->mem;
    vm->code.mem = &vm->mem;
    if (vm->out_ud && vm->host_out)
        vm->out_ud = vm;
}

/* ---- copying the state ----
 *
 * Each old object gets one counterpart, keeping sharing and cycles intact. copy_value makes
 * the object, fill_object visits its children later: depth costs no C stack. Large arrays
 * hand over their storage only when the whole graph has been accepted. */

typedef struct Pair {
    Obj *from, *to;
} Pair;

typedef struct Move {
    VM *from, *to;
    const char *var; /* the variable being copied, for messages */
    Pair *map;       /* open addressing, by the address of the original; cap is a power of two */
    size_t cap;
    Pair *todo; /* every copy in the order it was made; those not filled yet are at the end. Stays
                   whole, because commit_candidate looks for the host objects in it */
    size_t ntodo, ctodo;
    char why[400]; /* the reason of a refusal */
} Move;

/* Always false. */
static bool refuse(Move *m, const char *fmt, ...) {
    int n = snprintf(m->why, sizeof m->why, "%.150s cannot be carried over: ", m->var);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m->why + n, sizeof m->why - (size_t)n, fmt, ap);
    va_end(ap);
    return false;
}

/* The place of o in the map, or the free one where it belongs. */
static size_t find_place(const Pair *map, size_t cap, const Obj *o) {
    size_t i = ((uintptr_t)o >> 4) * 2654435761u & (cap - 1);
    while (map[i].from && map[i].from != o)
        i = (i + 1) & (cap - 1);
    return i;
}

static void remember_copy(Move *m, Obj *from, Obj *to) {
    Mem *mem = &m->to->mem;
    if (m->ntodo * 2 >= m->cap) {
        size_t cap = m->cap ? m->cap * 2 : 64;
        Pair *map = mem_alloc(mem, mem_mul(mem, cap, sizeof *map));
        memset(map, 0, cap * sizeof *map);
        for (size_t i = 0; i < m->cap; i++) {
            if (m->map[i].from)
                map[find_place(map, cap, m->map[i].from)] = m->map[i];
        }
        mem_free(mem, m->map);
        m->map = map;
        m->cap = cap;
    }
    if (m->ntodo == m->ctodo) {
        size_t cap = m->ctodo ? m->ctodo * 2 : 32;
        m->todo = mem_realloc(mem, m->todo, mem_mul(mem, cap, sizeof *m->todo));
        m->ctodo = cap;
    }
    m->map[find_place(m->map, m->cap, from)] = m->todo[m->ntodo++] = (Pair){from, to};
}

/* The name in the table of another machine. */
static Atom *name_in(VM *vm, const Atom *a) {
    return atom_n(vm->at, a->s, a->len);
}

/* Shapes describe a type including the definitions behind its names; NULL is an unknown one. */
static bool same_shape(const char *a, const char *b) {
    return a && b ? !strcmp(a, b) : a == b;
}

/* Whether c is, extends or implements the class of that name. Names, because the two belong to
 * different programs. */
static bool has_ancestor(const Class *c, const Atom *name) {
    for (const Class *k = c; k; k = k->super) {
        if (!strcmp(k->name->s, name->s))
            return true;
        for (int i = 0; i < k->nif; i++) {
            if (!strcmp(k->ifaces[i]->name->s, name->s))
                return true;
        }
    }
    return false;
}

/* The class of the same name in the new program, provided that its instances look the same and
 * still fit wherever they did. NULL after a refusal. */
static Class *find_counterpart(Move *m, Class *old) {
    const char *name = old->name->s;
    Class *fresh = class_named(m->to, name, old->name->len);
    if (!fresh || fresh->kind != old->kind) {
        refuse(m, "the new program has no %.100s", name);
        return NULL;
    }
    if (!old->ftags && !strncmp(name, "sys.", 4)) {
        refuse(m, "a %.100s belongs to the running program", name);
        return NULL;
    }

    /* the same fields, in any order */
    if (fresh->nfields != old->nfields) {
        refuse(m, "the fields of %.100s have changed", name);
        return NULL;
    }
    for (int i = 0; i < old->nfields; i++) {
        Entry *e = table_get(&fresh->inst, name_in(m->to, old->fnames[i]));
        if (!e || e->kind != E_FIELD_ ||
            !same_shape(old->fshapes ? old->fshapes[i] : NULL,
                        fresh->fshapes ? fresh->fshapes[e->idx] : NULL)) {
            refuse(m, "%.100s.%.80s has changed", name, old->fnames[i]->s);
            return NULL;
        }
    }

    /* at least the same ancestors */
    for (Class *c = old; c; c = c->super) {
        if (!has_ancestor(fresh, c->name)) {
            refuse(m, "%.100s no longer extends %.100s", name, c->name->s);
            return NULL;
        }
        for (int i = 0; i < c->nif; i++) {
            if (!has_ancestor(fresh, c->ifaces[i]->name)) {
                refuse(m, "%.100s no longer implements %.100s", name, c->ifaces[i]->name->s);
                return NULL;
            }
        }
    }
    return fresh;
}

/* The same for a constructor of an enum. */
static Ctor *find_same_ctor(Move *m, Ctor *old) {
    Class *en = find_counterpart(m, old->en);
    if (!en)
        return NULL;
    for (int i = 0; i < en->nctors; i++) {
        Ctor *fresh = en->ctors[i];
        if (strcmp(fresh->name->s, old->name->s))
            continue;
        if (fresh->n == old->n && same_shape(fresh->shape, old->shape))
            return fresh;
        break;
    }
    refuse(m, "%.100s.%.80s has changed", old->en->name->s, old->name->s);
    return NULL;
}

/* The object of the new machine that stands for o: usually a new and still empty one, but classes
 * and enum values without arguments exist there already. Texts and bytes are complete at once. NULL
 * after a refusal. */
static Obj *make_counterpart(Move *m, Obj *o) {
    VM *to = m->to;
    switch (o->kind) {
    case O_NATIVE_STRING:
    case O_STR: {
        Str *s = (Str *)o, *copy = str_raw(to, s->len);
        memcpy(copy->s, s->s, s->len);
        copy->h.kind = o->kind;
        copy->cps = s->cps;
        return &copy->h;
    }
    case O_ARR: {
        Arr *a = (Arr *)o;
        /* Still compact sparse arrays. Otherwise leave the new array empty for commit. */
        bool move = arr_tag(a) ||
                    (a->v != a->initial && a->cap > ARR_MIN_CAP && a->n > a->cap / 2);
        Obj *copy = &arr_new(to, move ? 0 : a->n)->h;
        copy->flag = o->flag;
        return copy;
    }
    case O_ANON:
        return &anon_new(to, ((AnonO *)o)->n)->h;
    case O_INST: {
        Class *cls = find_counterpart(m, ((Inst *)o)->cls);
        return cls ? &inst_new(to, cls)->h : NULL;
    }
    case O_ENUM: {
        EnumV *e = (EnumV *)o;
        Ctor *ctor = find_same_ctor(m, e->c);
        if (!ctor)
            return NULL;
        if (!ctor->n && ctor->single.t != V_NULL)
            return ctor->single.u.o;
        EnumV *copy = vm_new_enum(to, ctor, e->n);
        if (!ctor->n)
            ctor->single = OBJV(copy);
        return &copy->h;
    }
    case O_CLASS: {
        Class *cls = find_counterpart(m, (Class *)o);
        return cls ? &cls->h : NULL;
    }
    case O_MAP: {
        MapO *copy = (MapO *)vm_alloc(to, sizeof *copy, O_MAP);
        copy->mode = ((MapO *)o)->mode;
        return &copy->h;
    }
    case O_BYTES: {
        BytesO *copy = bytes_new(to, ((BytesO *)o)->n);
        if (copy->n)
            memcpy(copy->b, ((BytesO *)o)->b, (size_t)copy->n);
        copy->regex = ((BytesO *)o)->regex;
        return &copy->h;
    }
    case O_BUF: {
        BufO *b = (BufO *)o, *copy = (BufO *)vm_alloc(to, sizeof *copy, O_BUF);
        if (b->n) {
            copy->s = mem_alloc(&to->mem, b->n + 1);
            memcpy(copy->s, b->s, b->n);
            copy->s[b->n] = 0;
            copy->n = b->n;
            copy->cap = b->n + 1;
            copy->cps = b->cps;
            to->bytes += copy->cap;
        }
        return &copy->h;
    }
    case O_NATIVE: {
        /* no drop function: the original stays responsible for the pointer until the candidate has
         * won, see commit_candidate */
        NativeO *native = (NativeO *)o, *copy = (NativeO *)vm_alloc(to, sizeof *copy, O_NATIVE);
        copy->type = name_in(to, native->type);
        copy->p = native->p;
        copy->ud = native->ud;
        if (class_named(to, native->type->s, native->type->len))
            return &copy->h;
        refuse(m, "the new program has no %.100s", native->type->s);
        return NULL;
    }
    case O_FUNC:
        refuse(m, "it holds a function");
        return NULL;
    default:
        refuse(m, "it holds a value that belongs to the running program");
        return NULL;
    }
}

/* The copy of one value. The contents of a new object follow later, see fill_object. */
static bool copy_value(Move *m, Value v, Value *out) {
    *out = v;
    if (v.t != V_OBJ)
        return true;
    if (m->cap) {
        Pair *known = &m->map[find_place(m->map, m->cap, v.u.o)];
        if (known->from) {
            *out = OBJV(known->to);
            return true;
        }
    }
    Obj *copy = make_counterpart(m, v.u.o);
    if (!copy)
        return false;
    remember_copy(m, v.u.o, copy);
    *out = OBJV(copy);
    return true;
}

/* Copies what the object refers to. */
static bool fill_object(Move *m, Obj *from, Obj *to) {
    VM *vm = m->to;
    Value v;
    switch (from->kind) {
    case O_ARR: {
        Arr *a = (Arr *)from, *b = (Arr *)to;
        if (arr_tag(a))
            return true; /* scalars only, always moved */
        /* Discover all references now, including cycles. The old storage stays
         * untouched if a later value cannot be copied or the budget runs out. */
        if (!b->v) {
            for (int i = 0; i < a->n; i++) {
                if (a->v[i].t == V_OBJ && !copy_value(m, a->v[i], &v))
                    return false;
            }
        } else {
            for (int i = 0; i < a->n; i++) {
                if (!copy_value(m, a->v[i], &v))
                    return false;
                arr_push(vm, b, v);
            }
        }
        return true;
    }
    case O_ANON:
        for (int i = 0; i < ((AnonO *)from)->n; i++) {
            if (!copy_value(m, ((AnonO *)from)->v[i], &v))
                return false;
            anon_set(vm, (AnonO *)to, name_in(vm, ((AnonO *)from)->k[i]), v);
        }
        return true;
    case O_INST: {
        Inst *a = (Inst *)from, *b = (Inst *)to;
        for (int i = 0; i < a->cls->nfields; i++) {
            if (!copy_value(m, a->f[i], &v))
                return false;
            b->f[table_get(&b->cls->inst, name_in(vm, a->cls->fnames[i]))->idx] = v;
        }
        return true;
    }
    case O_ENUM:
        for (int i = 0; i < ((EnumV *)from)->n; i++) {
            if (!copy_value(m, ((EnumV *)from)->a[i], &((EnumV *)to)->a[i]))
                return false;
        }
        return true;
    case O_MAP: {
        MapO *a = (MapO *)from, *b = (MapO *)to;
        map_like(vm, b, a);
        for (int i = 0; i < a->used; i++) {
            if (a->e[i].next == MAP_HOLE)
                continue;
            if (!copy_value(m, a->e[i].k, &b->e[i].k) || !copy_value(m, a->e[i].v, &b->e[i].v))
                return false;
        }
        map_rehash(vm, b); /* keys that are objects have other addresses now */
        return true;
    }
    default:
        return true;
    }
}

/* Copies the variables that the host has named, with everything they refer to. */
static bool carry_state(Move *m, const HxlReload *how) {
    for (size_t i = 0; i < how->state_count; i++) {
        m->var = how->state[i];
        Entry *old = static_entry(m->from, m->var, false, NULL),
              *fresh = static_entry(m->to, m->var, false, NULL);
        if (!fresh)
            return refuse(m, "the new program has no such variable");
        if (!old)
            continue; /* new in this program: starts with its initial value */
        const char *was = m->from->pr.gshapes[old->idx], *is = m->to->pr.gshapes[fresh->idx];
        if (!same_shape(was, is)) {
            was = m->from->pr.gtypes[old->idx];
            is = m->to->pr.gtypes[fresh->idx];
            return refuse(m, "its type was %.100s and is now %.100s%s", was ? was : "unknown",
                          is ? is : "unknown",
                          same_shape(was, is) ? " with another definition" : "");
        }
        if (!copy_value(m, m->from->pr.globals[old->idx], &m->to->pr.globals[fresh->idx]))
            return false;
    }
    /* filling an object may add further ones to the end */
    for (size_t i = 0; i < m->ntodo; i++) {
        if (!fill_object(m, m->todo[i].from, m->todo[i].to))
            return false;
    }
    return true;
}

/* ---- the exchange ---- */

/* What the host has set up through the interface: limits, output, functions, sources and
 * defines. */
static bool copy_settings(VM *vm, const VM *old) {
    vm->max_steps = old->max_steps;
    vm->permissions = old->permissions;
    vm->max_frames = old->max_frames;
    vm->stack_config = old->stack_config;
    vm->stamp = old->stamp; /* so that no number is given to two references */
    vm->gc_stress = old->gc_stress;
    vm->out = old->out;
    vm->host_out = old->host_out;
    vm->host_out_ud = old->host_out_ud;
    vm->out_ud = old->host_out ? (void *)vm : old->out_ud;
    memcpy(vm->rng, old->rng, sizeof vm->rng);
    vm->args = old->args;
    vm->nargs = old->nargs;
    vm->cwd = old->cwd;

    for (int i = 0; i < old->nhosts; i++) {
        const HostFn *h = &old->hosts[i];
        if (!host_bind(vm, h->name, h->sig, h->one, h->fn, h->ud))
            return false;
    }
    for (int i = 0; i < old->nsources; i++) {
        if (!hxl_source(vm, old->sources[i].path, old->sources[i].text, old->sources[i].len))
            return false;
    }
    for (int i = 0; i < old->ndefines; i++) { /* kept as "name=value" */
        const char *define = old->defines[i], *equals = strchr(define, '=');
        size_t length = (size_t)(equals - define);
        char *name = mem_alloc(&vm->mem, length + 1);
        memcpy(name, define, length);
        name[length] = 0;
        bool ok = hxl_define(vm, name, equals + 1);
        mem_free(&vm->mem, name);
        if (!ok)
            return false;
    }
    vm->resolve = old->resolve;
    vm->resolve_ud = old->resolve_ud;
    return true;
}

/* Makes vm an empty machine with the settings and bindings of the running one. False when memory
 * does not suffice, which is the only way in which taking over valid settings fails. */
static bool prepare_candidate(VM *vm, VM *old) {
    memset(vm, 0, sizeof *vm);
    mem_init(&vm->mem);
    vm->mem.up = &old->mem; /* the limit covers both */
    vm->mem.fail_after = old->mem.fail_after;
    old->mem.fail_after = -1;
    MemJump jb;
    vm->mem.oom = &jb;
    if (mem_setjmp(jb)) {
        vm->mem.oom = NULL;
        vm->mem.fail_after = -1;
        return false;
    }
    vm->at = &vm->atoms;
    atoms_init(vm->at, &vm->mem);
    lex_keywords(vm->at);
    arena_init(&vm->code, &vm->mem);
    vm_init(vm);
    bool ok = copy_settings(vm, old);
    vm->mem.oom = NULL;
    return ok;
}

/* Whether the started candidate has what the host asks for. A program that has never run has no
 * state to carry over. Leaves the reason of a failure in vm->diag. */
static bool accept_candidate(VM *vm, VM *old, const HxlReload *how, Move *m) {
    for (size_t i = 0; i < how->function_count; i++) {
        if (!hxl_has(vm, how->functions[i * 2], how->functions[i * 2 + 1]))
            return false;
    }
    if (!how->state_count || !old->pr.compiled || !old->pr.inited)
        return true;

    MemJump jb;
    const bool gc = vm->gc_off;
    vm->mem.oom = &jb;
    if (mem_setjmp(jb)) { /* the candidate goes away as a whole, with map and todo */
        vm->mem.oom = NULL;
        vm->mem.fail_after = -1;
        vm->diag = out_of_memory;
        return false;
    }
    vm->gc_off = true; /* half-made copies are not reachable yet */
    bool ok = carry_state(m, how);
    vm->gc_off = gc;
    if (!ok) {
        mem_free(&vm->mem, m->map);
        set_error(vm, m->why);
    }
    vm->mem.oom = NULL;
    return ok;
}

/* Every object in the buffer already has an entry in the map. No more
 * allocation, type checks or callbacks are needed to finish the move. */
static void move_array(Move *m, Arr *a, Arr *b) {
    mem_adopt(&m->to->mem, a->v);
    b->v = a->v;
    b->n = a->n;
    b->cap = a->cap;
    m->to->bytes += (size_t)b->cap * (arr_tag(b) ? sizeof(int32_t) : sizeof *b->v);
    a->v = NULL;
    a->n = a->cap = 0;
    if (arr_tag(b))
        return;
    for (int i = 0; i < b->n; i++) {
        Value *v = &b->v[i];
        if (v->t == V_OBJ)
            v->u.o = m->map[find_place(m->map, m->cap, v->u.o)].to;
    }
}

/* The candidate has won. Nothing here can fail. */
static void commit_candidate(VM *vm, VM *old, Move *m) {
    /* host objects that were carried over are dropped by their copies from now on; vm_release then
     * drops the others */
    for (size_t i = 0; i < m->ntodo; i++) {
        if (m->todo[i].from->kind == O_ARR) {
            Arr *a = (Arr *)m->todo[i].from, *b = (Arr *)m->todo[i].to;
            if (a->n && !b->v)
                move_array(m, a, b);
        }
        if (m->todo[i].from->kind != O_NATIVE)
            continue;
        NativeO *from = (NativeO *)m->todo[i].from, *to = (NativeO *)m->todo[i].to;
        to->drop = from->drop;
        from->drop = NULL;
    }
    mem_free(&vm->mem, m->map);
    mem_free(&vm->mem, m->todo);
    refs_clear(vm); /* the host never saw what the start of the candidate lent */
    vm->mem.up = NULL;
    vm->mem.limit = old->mem.limit; /* its initializer may have raised or cleared the limit */
    if (vm->mem.peak < old->mem.peak)
        vm->mem.peak = old->mem.peak;
    vm->gcs += old->gcs;

    vm->dropping = true; /* the host knows both by the same name */
    vm_release(old);
    vm->dropping = false;
    mem_free_all(&old->mem);
    free(old);
    vm->diag = NULL;
}

/* A copy of the text in that memory, NULL when it has no room. */
static char *copy_message(Mem *mem, const char *text) {
    MemJump jb;
    mem->oom = &jb;
    if (mem_setjmp(jb)) {
        mem->oom = NULL;
        return NULL;
    }
    size_t size = strlen(text) + 1;
    char *copy = mem_alloc(mem, size);
    memcpy(copy, text, size);
    mem->oom = NULL;
    return copy;
}

/* The candidate has failed: back to the running program, with the limit it had. Of the candidate
 * only the message and the used-up reference numbers remain. */
static void restore_running(VM *vm, VM *old, size_t limit) {
    const char *text = vm->diag ? vm->diag : "";
    const uint64_t stamp = vm->stamp;
    vm_release(vm);
    old->mem.limit = limit;
    old->mem.fail_after = -1;
    /* the text may lie in the memory of the candidate, so it is copied before that goes */
    char *kept = text == out_of_memory ? NULL : copy_message(&old->mem, text);
    mem_free_all(&vm->mem);

    *vm = *old;
    fix_self_pointers(vm);
    free(old);
    vm->stamp = stamp;
    if (kept) {
        mem_free(&vm->mem, vm->diag_buf);
        vm->diag_buf = kept;
    }
    vm->diag = kept ? kept : out_of_memory;
}

/* Refuses what cannot even be tried, with the message set. */
static bool check_reload(VM *vm, const HxlReload *how) {
    if (vm->busy || vm->building) {
        set_error(vm, vm->busy ? "The program cannot be replaced while it runs"
                               : "Another program is being compiled");
        return false;
    }
    if ((how->function_count && !how->functions) || (how->state_count && !how->state)) {
        set_error(vm, "hxl_reload: a list is missing");
        return false;
    }
    for (size_t i = 0; i < how->state_count; i++) {
        if (!how->state[i]) {
            set_error(vm, "hxl_reload: a name is missing");
            return false;
        }
    }
    return true;
}

/* The phases are described at the head of this file. */
bool hxl_reload(HxlVM *vm, const char *filename, const char *source, size_t length,
                const HxlReload *options) {
    static const HxlReload nothing = {0};
    const HxlReload *how = options ? options : &nothing;
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    if (!check_reload(vm, how))
        return false;

    vm->has_thrown = vm->has_failed = false;
    VM *const old = malloc(sizeof *old);
    if (!old) {
        vm->diag = out_of_memory;
        return false;
    }
    *old = *vm;
    fix_self_pointers(old);
    const size_t previous_limit = old->mem.limit;

    Move m = {.from = old, .to = vm};
    bool ok = false;
    if (!prepare_candidate(vm, old))
        vm->diag = out_of_memory;
    else if (hxl_compile(vm, filename, source, length)) {
        if (vm_start(vm))
            ok = accept_candidate(vm, old, how, &m);
        else if (vm->exiting)
            set_error(vm, "The program called Sys.exit while it was starting");
    }
    if (ok)
        commit_candidate(vm, old, &m);
    else
        restore_running(vm, old, previous_limit);
    return ok;
}
