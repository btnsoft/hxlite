/* The border between the host and the program: references, checked values, calls both ways.
 *
 * Sections: recovery, references, values, declared types, from the host into the program, from the
 * program to the host, arrays and objects, enum values and bytes, static variables, host objects,
 * modules and limits.
 *
 * A call from the host, hxl_call and its relatives, takes these steps:
 *   hxl_call       finds the function, by the cached entry when the name is the one of last time
 *   call_checked   runs the static initializers once and gives the collector a chance
 *   vm_try_leaf    runs a function proven to be harmless without any protection, when the arguments
 *                  fit and the machine is idle; otherwise it has touched nothing and answers false
 *   from_outside   decides what the host may still use of the values lent to it so far
 *   guarded_call   sets the recovery point, takes the arguments, runs, reports, lends the result
 *   vm_call_proto  is the interpreter
 * A wrong argument ends in take_arguments: no instruction of the function has run then and *out is
 * as it was. Only the static initializers may already have run.
 *
 * In the other direction host_call runs a function of the host for the interpreter. */
#include "vm.h"
#include "typer.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

const char out_of_memory[] = "error[MEMORY] Out of memory";

/* ---- errors and recovery ---- */

/* Makes a copy of s the message of hxl_error. Without memory for it the message says just that. */
void set_error(VM *vm, const char *s) {
    vm->diag = NULL;
    size_t n = strlen(s);
    MemJump jb, *old = vm->mem.oom;
    vm->mem.oom = &jb;
    if (mem_setjmp(jb)) {
        vm->diag = out_of_memory;
        vm->mem.oom = old;
        return;
    }
    /* s may be the previous message, which therefore goes away last */
    char *copy = mem_alloc(&vm->mem, n + 1);
    memcpy(copy, s, n + 1);
    mem_free(&vm->mem, vm->diag_buf);
    vm->diag = vm->diag_buf = copy;
    vm->mem.oom = old;
}

/* Sets the message. Always false, so that a function of the API can return it. */
static bool refuse(VM *vm, const char *fmt, ...) {
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    set_error(vm, b);
    return false;
}

/* Everything that may allocate on behalf of the host runs between ENTER and LEAVE. Running out of
 * memory in between makes the function return false with out_of_memory as its message. A function
 * that has entered may only return through LEAVE, or after restoring mem.oom from old_ itself.
 *
 * Values taken from the host need no roots: nothing collects before they are on the stack of the
 * call they belong to, or in the object they are stored in. That is why safe_point and make_room
 * stand before take in every function below. */
#define ENTER(vm) ENTER_IF(vm, true)
/* setjmp costs two system calls on some systems, many times the work of reading a field: what is
 * known not to allocate goes without. The condition has to cover every allocation up to LEAVE. */
#define ENTER_IF(vm, may_allocate)                                                                 \
    MemJump jb_, *old_ = (vm)->mem.oom;                                                            \
    (vm)->diag = NULL;                                                                             \
    if (may_allocate) {                                                                            \
        (vm)->mem.oom = &jb_;                                                                      \
        if (mem_setjmp(jb_)) {                                                                     \
            (vm)->mem.oom = old_;                                                                  \
            (vm)->diag = out_of_memory;                                                            \
            return false;                                                                          \
        }                                                                                          \
    }
#define LEAVE(vm, r)                                                                               \
    do {                                                                                           \
        bool r_ = (r);                                                                             \
        (vm)->mem.oom = old_;                                                                      \
        return r_;                                                                                 \
    } while (0)

/* A host that only makes values never reaches a safe point of the interpreter. */
static void safe_point(VM *vm) {
    if (vm->bytes > vm->next_gc && !vm->gc_off)
        vm_gc(vm);
}

/* Before n bytes are copied into the program. May collect. */
static void make_room(VM *vm, size_t n) {
    safe_point(vm);
    if (n < SIZE_MAX / 2)
        vm_room(vm, n + 256);
}

/* The second of two blocks that belong together. Without room for it the first is freed as well and
 * the failure goes on to the recovery point of the caller. */
static void *alloc_after(VM *vm, void *first, size_t n) {
    MemJump jb, *old = vm->mem.oom;
    vm->mem.oom = &jb;
    if (mem_setjmp(jb)) {
        vm->mem.oom = old;
        mem_free(&vm->mem, first);
        mem_oom(&vm->mem);
    }
    void *p = mem_alloc(&vm->mem, n);
    vm->mem.oom = old;
    return p;
}

/* ---- references ----
 *
 * The host never holds an object, only a reference: the number of a slot in vm->refs and the stamp
 * the slot had when it was lent. Every slot in use is a root of the collector. A slot that is used
 * again has a new stamp, by which references that have ended are recognized.
 *
 * vm->borrowed lists the slots in the order they were lent. Entries from vm->scope on belong to the
 * innermost host function that is running, or to the host itself when none is. scope_end ends them
 * unless they are kept. UINT32_MAX stands for an entry that hxl_release has ended before. */

/* Lends v until the current scope ends. May run out of memory, but never collects. */
static HxlRef ref_new(VM *vm, Value v) {
    /* The first stamp differs from VM to VM, also when one gets the address of another one that is
     * gone. */
    if (!vm->stamp) {
        const uint64_t address = (uint64_t)((uintptr_t)vm >> 4);
        const uint64_t microseconds = (uint64_t)(vm_now() * 1e6);
        vm->stamp = (address * 2654435761u ^ microseconds) << 24 | 1;
    }
    if (vm->nborrowed == vm->cborrowed) {
        uint32_t cap = vm->cborrowed ? vm->cborrowed * 2 : 32;
        vm->borrowed = mem_realloc(&vm->mem, vm->borrowed, sizeof *vm->borrowed * cap);
        vm->cborrowed = cap;
    }

    uint32_t slot;
    if (vm->free_ref) {
        slot = vm->free_ref - 1;
        vm->free_ref = vm->refs[slot].next;
    } else {
        if (vm->nrefs == vm->crefs) {
            uint32_t cap = vm->crefs ? vm->crefs * 2 : 32;
            vm->refs = mem_realloc(&vm->mem, vm->refs, mem_mul(&vm->mem, sizeof *vm->refs, cap));
            vm->crefs = cap;
        }
        slot = vm->nrefs++;
    }
    vm->refs[slot] = (RefSlot){.v = v, .stamp = vm->stamp++, .live = true};
    vm->borrowed[vm->nborrowed++] = slot;
    return (HxlRef){.vm = vm, .stamp = vm->refs[slot].stamp, .slot = slot};
}

/* Whether ref_new will not allocate. */
static bool has_ref_room(const VM *vm) {
    return vm->nborrowed < vm->cborrowed && (vm->free_ref || vm->nrefs < vm->crefs);
}

static void ref_drop(VM *vm, uint32_t i) {
    vm->refs[i] = (RefSlot){.v = NULLV, .next = vm->free_ref};
    vm->free_ref = i + 1;
}

/* The slot of a reference that has not ended, or NULL. */
static RefSlot *find_ref(VM *vm, const HxlRef *r) {
    if (r->vm != vm || r->slot >= vm->nrefs)
        return NULL;
    RefSlot *s = &vm->refs[r->slot];
    return s->live && s->stamp == r->stamp ? s : NULL;
}

/* Ends what was borrowed at positions from..to-1 and closes the gap. A kept reference leaves the
 * list, too: from now on only hxl_release ends it. */
static void scope_end(VM *vm, uint32_t from, uint32_t to) {
    if (from == to)
        return;
    for (uint32_t i = from; i < to; i++) {
        uint32_t slot = vm->borrowed[i];
        if (slot != UINT32_MAX && vm->refs[slot].live && !vm->refs[slot].kept)
            ref_drop(vm, slot);
    }
    if (vm->nborrowed == to + 1)
        vm->borrowed[from] = vm->borrowed[to];
    else if (vm->nborrowed > to)
        memmove(vm->borrowed + from, vm->borrowed + to,
                sizeof *vm->borrowed * (vm->nborrowed - to));
    vm->nborrowed -= to - from;
}

void refs_clear(VM *vm) {
    vm->has_thrown = vm->has_failed = false;
    vm->nborrowed = vm->scope = vm->free_ref = 0;
    for (uint32_t i = vm->nrefs; i-- > 0;)
        ref_drop(vm, i);
}

bool hxl_keep(HxlVM *vm, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    if (!value)
        return refuse(vm, "No value was given");
    if (value->kind == HXL_STRING)
        return refuse(vm, "Copy the bytes of a string to keep them");
    if (value->kind < HXL_ARRAY)
        return true;
    RefSlot *s = find_ref(vm, &value->as.ref);
    if (!s)
        return refuse(vm, "The reference has ended or belongs to another VM");
    s->kept = true;
    return true;
}

bool hxl_release(HxlVM *vm, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    if (!value)
        return refuse(vm, "No value was given");
    if (value->kind < HXL_ARRAY)
        return true;
    if (!find_ref(vm, &value->as.ref))
        return refuse(vm, "The reference has ended or belongs to another VM");
    /* The slot may soon be lent again and then stands in the list a second time, so its old entry
     * must not end it. */
    uint32_t slot = value->as.ref.slot;
    for (uint32_t i = vm->nborrowed; i-- > 0;) {
        if (vm->borrowed[i] == slot) {
            vm->borrowed[i] = UINT32_MAX;
            break;
        }
    }
    while (vm->nborrowed > vm->scope && vm->borrowed[vm->nborrowed - 1] == UINT32_MAX)
        vm->nborrowed--;
    ref_drop(vm, slot);
    return true;
}

size_t hxl_scope(const HxlVM *vm) {
    return vm ? vm->nborrowed : 0;
}

void hxl_scope_end(HxlVM *vm, size_t scope) {
    if (vm_closed(vm) || scope >= vm->nborrowed)
        return;
    /* a host function cannot end what was lent to its callers */
    scope_end(vm, scope < vm->scope ? vm->scope : (uint32_t)scope, vm->nborrowed);
}

/* ---- values ---- */

HxlValue hxl_int(int32_t v) {
    return (HxlValue){.kind = HXL_INT, .as.i32 = v};
}

HxlValue hxl_bool(bool v) {
    return (HxlValue){.kind = HXL_BOOL, .as.boolean = v};
}

HxlValue hxl_float(double v) {
    return (HxlValue){.kind = HXL_FLOAT, .as.f64 = v};
}

HxlValue hxl_null(void) {
    return (HxlValue){.kind = HXL_NULL};
}

HxlValue hxl_bytes(const char *text, size_t length) {
    return (HxlValue){.kind = HXL_STRING, .as.string = {text, length}};
}

HxlValue hxl_string(const char *text) {
    return text ? hxl_bytes(text, strlen(text)) : hxl_null();
}

static HxlKind kind_of(Value v) {
    switch (v.t) {
    case V_NULL: return HXL_NULL;
    case V_BOOL: return HXL_BOOL;
    case V_INT: return HXL_INT;
    case V_FLOAT: return HXL_FLOAT;
    default: break;
    }
    switch (v.u.o->kind) {
    case O_STR: return HXL_STRING;
    case O_ARR: return HXL_ARRAY;
    case O_ANON:
    case O_INST: return HXL_OBJECT;
    case O_FUNC: return HXL_FUNCTION;
    case O_NATIVE: return HXL_NATIVE;
    default: return HXL_OTHER;
    }
}

/* Whether the last thing lent in this scope is the same object. */
static bool is_last_lent(const VM *vm, Value v) {
    if (vm->nborrowed == vm->scope)
        return false;
    uint32_t slot = vm->borrowed[vm->nborrowed - 1];
    if (slot == UINT32_MAX)
        return false;
    const Value last = vm->refs[slot].v;
    return last.t == V_OBJ && last.u.o == v.u.o;
}

/* v as the host sees it, NULL for t when its declared type is unknown. Strings and objects are
 * borrowed: this may allocate a reference, but never collects. */
static HxlValue lend(VM *vm, Value v, const Tag *t) {
    HxlValue r = {.kind = kind_of(v)};
    if (t && t->kind == CORE_VOID)
        return (HxlValue){.kind = HXL_VOID};
    if (t && t->kind == CORE_FLOAT && v.t == V_INT)
        return hxl_float(v.u.i);
    switch (r.kind) {
    case HXL_BOOL:
        r.as.boolean = v.u.i != 0;
        break;
    case HXL_INT:
        r.as.i32 = v.u.i;
        break;
    case HXL_FLOAT:
        r.as.f64 = v.u.f;
        break;
    case HXL_STRING:
        /* The reference only keeps the bytes alive, the host does not get to see it. Lending the
         * same string again needs no other. */
        if (!is_last_lent(vm, v))
            ref_new(vm, v);
        r.as.string.bytes = AS(Str, v)->s;
        r.as.string.length = AS(Str, v)->len;
        break;
    default:
        if (r.kind >= HXL_ARRAY)
            r.as.ref = ref_new(vm, v);
        break;
    }
    return r;
}

/* Checks a value of the host and makes it one of the program. A string is copied, which may run out
 * of memory; the rest does not allocate. Never collects. */
static bool take(VM *vm, const HxlValue *h, Value *out) {
    *out = NULLV;
    switch (h->kind) {
    case HXL_VOID:
    case HXL_NULL:
        return true;
    case HXL_INT:
        *out = INTV(h->as.i32);
        return true;
    case HXL_BOOL:
        *out = BOOLV(h->as.boolean);
        return true;
    case HXL_FLOAT:
        *out = FLOATV(h->as.f64);
        return true;
    case HXL_STRING: {
        if (!h->as.string.bytes && h->as.string.length)
            return refuse(vm, "A string without bytes");
        if (h->as.string.length > INT32_MAX - 64)
            return refuse(vm, "The string is too long");
        size_t n = h->as.string.length, chars;
        if (!utf8_validate(h->as.string.bytes, n, &chars))
            return refuse(vm, "The string is not valid UTF-8");
        Str *s = str_raw(vm, n);
        if (n)
            memcpy(s->s, h->as.string.bytes, n);
        s->cps = (uint32_t)chars;
        *out = OBJV(s);
        return true;
    }
    case HXL_ARRAY:
    case HXL_OBJECT:
    case HXL_FUNCTION:
    case HXL_NATIVE:
    case HXL_OTHER: {
        RefSlot *s = find_ref(vm, &h->as.ref);
        if (!s)
            return refuse(vm, "The reference has ended or belongs to another VM");
        if (kind_of(s->v) != h->kind)
            return refuse(vm, "The reference does not name a value of this kind");
        *out = s->v;
        return true;
    }
    }
    return refuse(vm, "Unknown kind of value");
}

/* Bytes that taking these arguments will copy. Lengths that take() refuses do not count. */
static size_t text_bytes(size_t argc, const HxlValue *argv) {
    size_t bytes = 0;
    for (size_t i = 0; i < argc; i++) {
        if (argv[i].kind == HXL_STRING && argv[i].as.string.length < INT32_MAX)
            bytes += argv[i].as.string.length;
    }
    return bytes;
}

/* ---- declared types ---- */

const char *tag_name(const Tag *t) {
    static const char *const names[] = {
        [0] = "Dynamic",
        [CORE_INT] = "Int",
        [CORE_FLOAT] = "Float",
        [CORE_BOOL] = "Bool",
        [CORE_DYNAMIC] = "Dynamic",
        [CORE_VOID] = "Void",
        [CORE_CLASS] = "Class",
        [CORE_ENUM] = "Enum",
        [CORE_STRING] = "String",
        [CORE_ARRAY] = "Array",
        [CORE_OTHER] = "Dynamic",
        [TAG_OBJECT] = "structure",
        [TAG_FUNC] = "function",
    };
    return t->kind == TAG_CLASS ? t->cls->s : names[t->kind];
}

const char *value_name(VM *vm, Value v) {
    static const char *const names[] = {
        [V_NULL] = "null",
        [V_BOOL] = "Bool",
        [V_INT] = "Int",
        [V_FLOAT] = "Float",
    };
    if (v.t != V_OBJ)
        return names[v.t];
    Class *c = class_of(vm, v);
    if (c)
        return c->name->s;
    switch (v.u.o->kind) {
    case O_ANON: return "structure";
    case O_FUNC: return "function";
    case O_ENUM: return AS(EnumV, v)->c->en->name->s;
    case O_CLASS: return "Class";
    case O_NATIVE: return AS(NativeO, v)->type->s;
    default: return "value";
    }
}

Class *class_named(VM *vm, const char *name, size_t len) {
    for (int i = 0; i < vm->pr.classes.n; i++) {
        Class *c = vm->pr.classes.v[i];
        if (c->name->len == len && !memcmp(c->name->s, name, len))
            return c;
    }
    return NULL;
}

/* Whether a variable of the declared type may hold v. An Int passes for a Float; storing it is
 * another matter, see widen. The class of a tag is looked up once and remembered. */
bool tag_accepts(VM *vm, Tag *t, Value v) {
    if (!t->kind)
        return true;
    if (v.t == V_NULL)
        return t->null;
    switch (t->kind) {
    case CORE_INT:
        return v.t == V_INT;
    case CORE_FLOAT:
        return v.t == V_INT || v.t == V_FLOAT;
    case CORE_BOOL:
        return v.t == V_BOOL;
    case CORE_STRING:
        return is_obj(v, O_STR);
    case CORE_ARRAY:
        return is_obj(v, O_ARR);
    case CORE_CLASS:
    case CORE_ENUM:
        return is_obj(v, O_CLASS);
    case CORE_VOID:
        return false;
    case TAG_OBJECT:
        return is_obj(v, O_ANON) || is_obj(v, O_INST);
    case TAG_FUNC:
        return is_obj(v, O_FUNC);
    case TAG_CLASS:
        if (!t->rt)
            t->rt = class_named(vm, t->cls->s, t->cls->len);
        if (is_obj(v, O_NATIVE) && AS(NativeO, v)->type == t->cls)
            return true;
        return t->rt ? val_is(vm, v, t->rt) : false;
    default:
        return true;
    }
}

/* An accepted value as it is stored: an Int in the place of a Float becomes one. */
static inline Value widen(const Tag *t, Value v) {
    return t->kind == CORE_FLOAT && v.t == V_INT ? FLOATV(v.u.i) : v;
}

/* Whether two signatures say the same. Spaces do not count. */
bool same_signature(const char *a, const char *b) {
    for (;; a++, b++) {
        while (*a == ' ')
            a++;
        while (*b == ' ')
            b++;
        if (*a != *b)
            return false;
        if (!*a)
            return true;
    }
}

/* ---- from the host into the program ---- */

#define MAX_ARGS 32 /* parameters a function may have, in either direction */

/* Checks and converts arguments into v, which has room for MAX_ARGS + 1 values. On entry the first
 * *n of them are there already: the receiver, when there is one. On success *n counts them all.
 * exact: optional parameters may not be left out. */
static bool take_arguments(VM *vm, Proto *p, bool exact, size_t argc, const HxlValue *argv,
                           Value *v, int *n) {
    int at = *n;
    /* declared parameters; the receiver is in v already or part of the function value */
    int total = p->nargs - (at || p->is_method ? 1 : 0);
    if (total < 0)
        total = 0;
    if (argc && !argv)
        return refuse(vm, "Arguments are missing");

    /* This is the last time anything is collected before the call: from here on the values are only
     * in v, where the collector does not see them. */
    size_t text = text_bytes(argc, argv);
    if (text) {
        for (int i = 0; i < at; i++)
            ROOT(vm, v[i]);
        make_room(vm, text);
        vm->ntemps -= at;
    }

    /* A rest parameter gathers what is left. One array in its place is all of it already. */
    const bool gather =
        p->rest && total && (argc != (size_t)total || argv[argc - 1].kind != HXL_ARRAY);
    const size_t given = argc;
    if (gather) {
        if (argc + 1 < (size_t)total)
            return refuse(vm, "Wrong number of arguments: %d expected, %zu given", total - 1, argc);
        argc = (size_t)total - 1;
    }
    if (argc > (size_t)total && !(p->varargs && argc < MAX_ARGS))
        return refuse(vm, "Wrong number of arguments: %d expected, %zu given", total, argc);
    for (int i = (int)argc; i < total && !gather; i++) {
        if (exact || !p->tags || !p->tags[i].opt)
            return refuse(vm, "Wrong number of arguments: %d expected, %zu given", total, argc);
    }

    for (size_t i = 0; i < argc; i++) {
        Value arg;
        if (!take(vm, &argv[i], &arg))
            return false;
        if (p->tags && i < (size_t)total) {
            Tag *tag = &p->tags[i];
            if (!tag_accepts(vm, tag, arg))
                return refuse(
                    vm,
                    "Argument type does not match the function: argument %zu is %s, expected %s",
                    i + 1, value_name(vm, arg), tag_name(tag));
            arg = widen(tag, arg);
        }
        v[at++] = arg;
    }
    if (gather) {
        Arr *rest = arr_new(vm, 0);
        for (size_t i = argc; i < given; i++) {
            Value arg;
            if (!take(vm, &argv[i], &arg))
                return false;
            arr_push(vm, rest, arg);
        }
        v[at++] = OBJV(rest);
    }
    *n = at;
    return true;
}

/* The part of a call that deals with values of the host. */
typedef struct Outside {
    bool exact;       /* as in take_arguments */
    size_t argc;
    const HxlValue *argv;
    const Tag *ret;   /* declared result, NULL when it is not known */
    HxlValue *out;    /* place for the result, NULL when nobody asks */
} Outside;

/* The state of the machine that a call from the host leaves as it was, however it ends. */
typedef struct Saved {
    MemJump *oom;
    struct Thread *cur;
    int nframes, ntemps, depth;
    bool noted;
    uint32_t scope;
} Saved;

/* Undoes what is stacked up: frames, temporary roots, nested loops, the turn of another thread. */
static void restore_saved(VM *vm, const Saved *s) {
    thread_return(vm, s->cur);
    vm_restore_frames(vm, s->nframes);
    vm->ntemps = s->ntemps;
    vm->depth = s->depth;
    vm->noted = s->noted;
    vm->scope = s->scope;
    vm->mem.oom = s->oom;
}

/* The way out when memory has run out somewhere in the call, after the longjmp. The machine and the
 * loaded program stay usable; what the program had changed so far stays changed. */
static void abandon_call(VM *vm, const Saved *saved, int level, bool outer, bool from_host) {
    vm->mem.fail_after = -1;
    if (from_host)
        scope_end(vm, saved->scope, vm->nborrowed);
    if (outer)
        threads_drop(vm);
    mem_drop_scratch(&vm->mem, level);
    /* this also puts the recovery point of the caller back: jb ends with guarded_call */
    restore_saved(vm, saved);
    vm->has_thrown = false;
    if (outer) {
        vm->exc = NULLV;
        vm_gc(vm);
    } else {
        threads_cut(vm, saved->depth);
    }
    vm->mem.level = --vm->busy;
    vm->hard = !outer; /* the budget is spent for everybody on the way out */
    vm->exc = NULLV;
    vm->diag = out_of_memory;
}

/* A call that is not made from inside of another one starts with an idle machine and a new budget
 * of steps. n values in args need roots unless they come from references of the host. */
static void begin_outer_call(VM *vm, const Value *args, int n, bool from_host) {
    vm_restore_frames(vm, 0);
    vm->ntemps = vm->depth = 0;
    vm->exiting = false;
    vm->hard = false;
    vm->steps = 0;
    vm->exc_file = NULL;
    vm->ntrace = 0;
    /* close to the limit nothing may be left for the way to the first safe point */
    if (mem_left(&vm->mem) < 1u << 16) {
        for (int i = 0; !from_host && i < n; i++)
            ROOT(vm, args[i]);
        vm_gc(vm);
        vm->ntemps = 0;
    }
    vm_pace(vm);
}

/* The exception that ended the call becomes the message, and the value hxl_exception gives. */
static void report_uncaught(VM *vm) {
    const Value exception = vm->exc;
    const bool limit = vm->hard;
    ROOT(vm, exception);
    Buf b;
    buf_init(&b, &vm->mem);
    vm_report(vm, &b); /* may run a toString of the program, and that may call the host */
    vm->thrown = exception;
    vm->has_thrown = !limit && !vm->hard;
    set_error(vm, buf_cstr(&b));
    buf_free(&b);
}

/* What came through Dynamic is checked here, like the arguments of a host function. */
static bool deliver_result(VM *vm, const Outside *o, Value result, const HxlRef *handle) {
    if (o->ret && o->ret->kind != CORE_VOID && result.t != V_NULL &&
        !tag_accepts(vm, (Tag *)o->ret, result))
        return refuse(vm, "The function returned %.200s, expected %.200s", value_name(vm, result),
                      tag_name(o->ret));
    if (!o->out)
        return true;
    if (handle && result.t == V_OBJ) {
        /* Nested calls may have grown refs, but the reserved slot and stamp
         * are stable. Filling it directly avoids dropping and lending it again. */
        vm->refs[handle->slot].v = result;
        *o->out = is_obj(result, O_STR)
                      ? hxl_bytes(AS(Str, result)->s, AS(Str, result)->len)
                      : (HxlValue){.kind = kind_of(result), .as.ref = *handle};
    } else {
        *o->out = lend(vm, result, o->ret);
    }
    return true;
}

/* Whether the result will need a reference: anything that is not known to be a plain number. */
static bool needs_result_ref(const Outside *o) {
    if (!o || !o->out)
        return false;
    const int kind = o->ret ? o->ret->kind : CORE_DYNAMIC;
    return kind != CORE_VOID && kind != CORE_INT && kind != CORE_FLOAT && kind != CORE_BOOL;
}

/* Runs p, or the function value fn when p is NULL, behind a recovery point. o is NULL for calls the
 * machine makes itself: their arguments are ready in args and *ret is all they need. Otherwise args
 * holds the receiver, if any, and has room for the arguments of the host.
 *
 * False: the program threw, a limit was reached, an argument or the result did not fit, all with a
 * message; or it ended itself, which vm->exiting tells. Frames, roots, scope and recovery point are
 * as before in every case. */
static bool guarded_call(VM *vm, Proto *p, Value fn, Value *args, int n, Value *ret,
                         const Outside *o) {
    vm->diag = NULL;
    vm->has_thrown = false;
    const bool outer = vm->busy == 0;
    if (!outer && vm->exiting)
        return false; /* nothing runs after Sys.exit */
    const Saved saved = {
        .oom = vm->mem.oom,
        .cur = vm->cur,
        .nframes = outer ? 0 : vm->nframes,
        .ntemps = outer ? 0 : vm->ntemps,
        .depth = outer ? 0 : vm->depth,
        .noted = vm->noted,
        .scope = vm->scope,
    };
    MemJump jb;
    vm->mem.oom = &jb;
    vm->busy++;
    const int level = vm->mem.level = vm->busy;
    if (mem_setjmp(jb)) {
        /* only what has not changed since setjmp may be read here */
        abandon_call(vm, &saved, level, outer, o != NULL);
        return false;
    }

    if (outer)
        begin_outer_call(vm, args, n, o != NULL);
    vm->noted = false;
    if (o && !take_arguments(vm, p ? p : AS(FuncO, fn)->p, o->exact, o->argc, o->argv, args, &n)) {
        restore_saved(vm, &saved);
        vm->mem.level = --vm->busy;
        return false;
    }

    /* A handle must still fit after the script has committed a side effect.
     * Keep its slot out of reach of nested calls and their borrowed values. */
    const bool reserve = needs_result_ref(o);
    HxlRef handle;
    if (reserve) {
        handle = ref_new(vm, NULLV);
        vm->scope = vm->nborrowed;
    }
    bool ok = p ? vm_call_proto(vm, p, args, n, ret) : vm_run(vm, fn, args, n, ret);
    const bool threw = !ok && !vm->exiting;
    if (o && ok && !vm->exiting)
        ok = deliver_result(vm, o, *ret, reserve ? &handle : NULL);
    if (reserve) {
        if (!ok || vm->exiting || ret->t != V_OBJ)
            scope_end(vm, saved.scope, saved.scope + 1);
        vm->scope = saved.scope;
    }
    if (threw)
        report_uncaught(vm);
    else
        vm->has_thrown = false; /* what a host function got to see on the way is not the result */
    restore_saved(vm, &saved);
    vm->mem.level = --vm->busy;
    if (outer)
        vm->hard = false;
    return ok;
}

bool guarded(VM *vm, Proto *p, Value *args, int n, Value *ret) {
    return guarded_call(vm, p, NULLV, args, n, ret, NULL);
}

/* Static initializers run before the first call, on a budget of their own. When they fail the next
 * call starts them again from nothing, so no function ever sees half of them. */
bool vm_start(VM *vm) {
    Value r;
    if (vm->pr.inited)
        return true;
    /* set first: an initializer may call a host function that calls back into the program */
    vm->pr.inited = true;
    if (guarded(vm, vm->pr.init, NULL, 0, &r) && !vm->exiting)
        return true;
    for (int i = 0; i < vm->pr.nglobals; i++)
        vm->pr.globals[i] = NULLV;
    vm->pr.inited = false;
    threads_drop(vm);
    return false;
}

static bool require_program(VM *vm) {
    return vm->pr.compiled || refuse(vm, "No compiled program");
}

/* Finds "pack.Class.name" among the static functions, or among the static variables when method is
 * false. Looks through every class; hxl_call therefore remembers the last answer. */
Entry *static_entry(VM *vm, const char *name, bool method, Class **owner) {
    const char *dot = name ? strrchr(name, '.') : NULL;
    if (!dot)
        return NULL;
    for (int i = 0; i < vm->pr.classes.n; i++) {
        Class *c = vm->pr.classes.v[i];
        if (c->name->len != (size_t)(dot - name) || memcmp(c->name->s, name, c->name->len))
            continue;
        for (uint32_t k = 0; c->stat.e && k <= c->stat.mask; k++) {
            Entry *e = &c->stat.e[k];
            if (e->name && e->kind == (method ? E_SMETHOD : E_STATIC) &&
                !strcmp(e->name->s, dot + 1)) {
                if (owner)
                    *owner = c;
                return e;
            }
        }
    }
    return NULL;
}

static bool refuse_ended(VM *vm) {
    return refuse(vm, "The program ended itself with Sys.exit(%d)", vm->exit_code);
}

/* A protected call with arguments of the host. What had been lent to the host before the call has
 * served its purpose after it, an argument at the latest; inside a host function it stays until
 * that one returns. The result is borrowed anew.
 *
 * *out is written last and only on success. It may be the same variable as an argument. */
static bool from_outside(VM *vm, Proto *p, Value fn, Value *v, int n, Outside *o) {
    HxlValue result = {.kind = HXL_VOID};
    Value r = NULLV;
    HxlValue *out = o->out;
    const uint32_t before = vm->nborrowed, scope = vm->scope;
    o->out = out ? &result : NULL;
    vm->scope = before;
    bool ok = guarded_call(vm, p, fn, v, n, &r, o);
    vm->scope = scope;
    if (vm->busy == 0) {
        scope_end(vm, 0, before);
        errs_flush(vm, ok || vm->exiting);
    }
    if (vm->exiting)
        return refuse_ended(vm);
    if (ok && out)
        *out = result;
    return ok;
}

/* Calls a function that has been found. self is the receiver of a method.
 *
 * Proto.scalar_leaf comes from the verifier (is_scalar_leaf in verify.c): straight-line code over
 * numbers that cannot throw, allocate, call or loop. Only for such a function vm_try_leaf may leave
 * out the recovery point, the scope and the budget. It checks the arguments itself; when it answers
 * false nothing has happened and the protected way repeats the check to word the message. */
static bool call_checked(VM *vm, Proto *p, Value self, size_t argc, const HxlValue *argv,
                         HxlValue *out) {
    Value v[MAX_ARGS + 1];
    vm->diag = NULL;
    if (!vm_start(vm))
        return vm->exiting ? refuse_ended(vm) : false;
    safe_point(vm);
    if (p->nargs > MAX_ARGS)
        return refuse(vm, "Functions with more than %d parameters cannot be called from outside",
                      MAX_ARGS);
    if (p->scalar_leaf && vm_try_leaf(vm, p, argc, argv, out))
        return true;
    v[0] = self;
    return from_outside(vm, p, NULLV, v, p->is_method ? 1 : 0,
                        &(Outside){false, argc, argv, p->tags ? &p->ret : NULL, out});
}

/* The entry hxl_call found last when it has this name, or NULL. The names are compared: the host
 * may write another one to the same address. Both cached pointers end with the program. */
static Entry *lookup_last_static(const VM *vm, const char *name) {
    const Atom *owner = vm->pr.last_owner;
    if (!owner || strncmp(owner->s, name, owner->len) || name[owner->len] != '.')
        return NULL;
    Entry *e = vm->pr.last_static;
    return strcmp(e->name->s, name + owner->len + 1) ? NULL : e;
}

bool hxl_call(HxlVM *vm, const char *name, size_t argc, const HxlValue *argv, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    vm->has_thrown = false;
    vm->diag = NULL;
    if (!require_program(vm))
        return false;
    if (!name)
        return refuse(vm, "Functions are called by a name such as \"Main.tick\"");
    Entry *last = lookup_last_static(vm, name);
    if (last)
        return call_checked(vm, last->p, NULLV, argc, argv, out);
    if (!strchr(name, '.'))
        return refuse(vm, "Functions are called by a name such as \"Main.tick\"");

    Class *owner = NULL;
    Entry *e = static_entry(vm, name, true, &owner);
    if (e) {
        vm->pr.last_owner = owner->name;
        vm->pr.last_static = e;
        return call_checked(vm, e->p, NULLV, argc, argv, out);
    }
    if (static_entry(vm, name, false, NULL)) {
        /* a dynamic function or another variable that holds one */
        HxlValue f;
        if (!hxl_get_static(vm, name, &f))
            return false;
        if (f.kind != HXL_FUNCTION)
            return refuse(vm, "%.200s does not hold a function", name);
        return hxl_apply(vm, &f, argc, argv, out);
    }
    return refuse(vm, "Unknown function %.200s", name);
}

bool hxl_has(HxlVM *vm, const char *name, const char *signature) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    if (!require_program(vm))
        return false;
    Entry *e = static_entry(vm, name, true, NULL);
    if (!e)
        return refuse(vm, "Unknown function %.200s", name ? name : "");
    if (signature && (!e->p->sig || !same_signature(signature, e->p->sig)))
        return refuse(vm, "%.200s is %.150s, expected %.150s", name,
                      e->p->sig ? e->p->sig : "of unknown type", signature);
    return true;
}

bool hxl_method(HxlVM *vm, const HxlValue *object, const char *name, size_t argc,
                const HxlValue *argv, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    vm->has_thrown = false;
    vm->diag = NULL;
    if (!require_program(vm))
        return false;
    if (!object || !name)
        return refuse(vm, "hxl_method needs an object and a name");
    Value self;
    if (object->kind < HXL_ARRAY)
        return refuse(vm, "Only objects have methods");
    if (!take(vm, object, &self))
        return false;
    if (is_obj(self, O_ANON)) {
        HxlValue f;
        return hxl_get(vm, object, name, &f) && hxl_apply(vm, &f, argc, argv, out);
    }

    Class *c = class_of(vm, self);
    for (uint32_t k = 0; c && c->inst.e && k <= c->inst.mask; k++) {
        Entry *e = &c->inst.e[k];
        if (!e->name || strcmp(e->name->s, name))
            continue;
        if (e->kind == E_METHOD)
            return call_checked(vm, e->p, self, argc, argv, out);
        HxlValue f; /* a variable that holds a function */
        return hxl_get(vm, object, name, &f) && hxl_apply(vm, &f, argc, argv, out);
    }
    return refuse(vm, "%.200s has no method %.200s", value_name(vm, self), name);
}

bool hxl_apply(HxlVM *vm, const HxlValue *function, size_t argc, const HxlValue *argv,
               HxlValue *out) {
    if (vm_closed(vm))
        return false;
    vm->has_thrown = false;
    vm->diag = NULL;
    if (!require_program(vm))
        return false;
    if (!vm_start(vm))
        return vm->exiting ? refuse_ended(vm) : false;
    Value f; /* the reference it comes from is its root */
    Value v[MAX_ARGS + 1];
    if (!function || function->kind != HXL_FUNCTION)
        return refuse(vm, "The value is not a function");
    if (!take(vm, function, &f))
        return false;
    safe_point(vm);
    Proto *p = AS(FuncO, f)->p;
    if (p->nargs > MAX_ARGS)
        return refuse(vm, "Functions with more than %d parameters cannot be called from outside",
                      MAX_ARGS);
    if (p->scalar_leaf && !AS(FuncO, f)->bound && vm_try_leaf(vm, p, argc, argv, out))
        return true;
    return from_outside(vm, NULL, f, v, 0,
                        &(Outside){true, argc, argv, p->tags ? &p->ret : NULL, out});
}

bool hxl_events(HxlVM *vm, double *next) {
    if (vm_closed(vm))
        return false;
    vm->has_thrown = false;
    vm->diag = NULL;
    if (!require_program(vm))
        return false;
    if (vm->busy)
        return refuse(vm, "Events cannot run while the program runs");
    double at = HUGE_VAL;
    Entry *pump = static_entry(vm, "sys.thread.EventLoop.pump", true, NULL);
    if (pump) {
        HxlValue due;
        if (!call_checked(vm, pump->p, NULLV, 0, NULL, &due))
            return false;
        at = due.kind == HXL_FLOAT ? due.as.f64 : (double)due.as.i32;
    }
    /* threads other than the main one, asleep until then or waiting for somebody */
    for (const Thread *t = vm->threads ? vm->threads->next : NULL; t; t = t->next) {
        const double wakes = t->woken ? 0 : t->until;
        if (wakes < at)
            at = wakes;
    }
    if (next) {
        const double left = at - vm_now();
        if (at > DBL_MAX)
            *next = -1; /* nothing is waiting */
        else
            *next = left > 0 ? left : 0;
    }
    return true;
}

/* ---- from the program to the host ---- */

/* Adds a function of the host or replaces the one of that name. Exactly one of `one` and `fn` is
 * given. The names are copied; when memory runs out the old binding stays. */
bool host_bind(VM *vm, const char *name, const char *sig, HxlNativeI32 one, HxlNative fn,
               void *ud) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    const char *dot = name ? strrchr(name, '.') : NULL;
    if ((!fn && !one) || !dot || dot == name || !dot[1])
        return refuse(vm, "Host functions need a name such as \"Host.twice\"");
    if (sig && (sig[0] != '(' || !strstr(sig, "->")))
        return refuse(vm, "A signature is written \"(Int, Float) -> String\"");
    if (vm->busy)
        return refuse(vm, "Host functions cannot be bound while the program runs");
    ENTER(vm);
    int at = -1;
    for (int i = 0; i < vm->nhosts; i++) {
        if (!strcmp(vm->hosts[i].name, name))
            at = i;
    }

    /* everything that can fail comes before the first change */
    char *text = NULL;
    if (at < 0)
        vm->hosts = mem_realloc(&vm->mem, vm->hosts, sizeof *vm->hosts * (size_t)(vm->nhosts + 1));
    if (sig) {
        text = mem_alloc(&vm->mem, strlen(sig) + 1);
        memcpy(text, sig, strlen(sig) + 1);
    }
    if (at < 0) {
        size_t n = strlen(name) + 1;
        char *copy = alloc_after(vm, text, n);
        memcpy(copy, name, n);
        at = vm->nhosts++;
        vm->hosts[at] = (HostFn){.name = copy};
    }
    mem_free(&vm->mem, vm->hosts[at].sig);
    vm->hosts[at] = (HostFn){
        .name = vm->hosts[at].name,
        .sig = text,
        .one = one,
        .fn = fn,
        .ud = ud,
        .late = vm->pr.compiled,
    };
    LEAVE(vm, true);
}

bool hxl_bind_i32(HxlVM *vm, const char *name, HxlNativeI32 fn, void *user_data) {
    return host_bind(vm, name, NULL, fn, NULL, user_data);
}

bool hxl_bind(HxlVM *vm, const char *name, const char *signature, HxlNative fn, void *user_data) {
    return host_bind(vm, name, signature, NULL, fn, user_data);
}

bool hxl_fail(HxlVM *vm, const char *message) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!message || !*message)
        message = "The host function failed";
    char *copy = mem_alloc(&vm->mem, strlen(message) + 1);
    memcpy(copy, message, strlen(message) + 1);
    if (!utf8_valid(copy, strlen(copy))) {
        /* scripts only see valid text */
        for (char *s = copy; *s; s++) {
            if ((unsigned char)*s > 127)
                *s = '?';
        }
    }
    mem_free(&vm->mem, vm->fail);
    vm->fail = copy;
    vm->has_failed = false;
    set_error(vm, copy);
    LEAVE(vm, false);
}

bool hxl_throw(HxlVM *vm, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    if (!value)
        return hxl_fail(vm, NULL);
    ENTER(vm);
    Value v;
    if (value->kind == HXL_STRING)
        make_room(vm, value->as.string.length);
    if (!take(vm, value, &v))
        LEAVE(vm, false);
    mem_free(&vm->mem, vm->fail);
    vm->fail = NULL;
    vm->failed = v;
    vm->has_failed = true;
    LEAVE(vm, false);
}

bool hxl_exception(HxlVM *vm, HxlValue *out) {
    if (vm_closed(vm) || !vm->has_thrown)
        return false;
    const char *why = vm->diag; /* asking does not end the message */
    ENTER(vm);
    HxlValue v = lend(vm, vm->thrown, NULL);
    if (out)
        *out = v;
    vm->diag = why;
    LEAVE(vm, true);
}

/* A host function has returned false. Throws what it gave to hxl_throw or hxl_fail, or else the
 * last message of the machine. */
static bool throw_host_failure(VM *vm, const char *name) {
    if (vm->has_failed) {
        vm->has_failed = false;
        return vm_throw_value(vm, vm->failed);
    }
    /* vm_throw copies the text before anything else can replace it */
    if (vm->fail)
        vm_throw(vm, "%s", vm->fail);
    else if (vm->diag)
        vm_throw(vm, "Host function %s failed: %s", name, vm->diag);
    else
        vm_throw(vm, "Host function %s failed", name);
    mem_free(&vm->mem, vm->fail);
    vm->fail = NULL;
    return false;
}

/* A call that the host function made has ended everything. Sys.exit unwinds without exception. */
static bool throw_stopped(VM *vm) {
    if (vm->exiting)
        return false;
    return vm_throw(vm, vm->steps > vm->max_steps ? "Step limit reached" : "Out of memory");
}

/* Connects an extern function that was unresolved when the program was compiled to the host
 * function that has been bound under its name since. False when there is still none. */
static bool try_resolve_host(VM *vm, Proto *p) {
    const size_t class_len = strlen(p->cls);
    for (int i = 0; p->host < 0 && i < vm->nhosts; i++) {
        const char *name = vm->hosts[i].name;
        if (!strncmp(name, p->cls, class_len) && name[class_len] == '.' &&
            !strcmp(name + class_len + 1, p->name->s))
            p->host = i + 1;
    }
    return p->host >= 0;
}

bool hxl_unbound(HxlVM *vm, size_t index, const char **name, const char **signature) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!require_program(vm))
        LEAVE(vm, false);
    for (int i = 0; i < vm->pr.protos.n; i++) {
        Proto *p = vm->pr.protos.v[i];
        if (!p || !p->foreign || try_resolve_host(vm, p))
            continue;
        if (index > 0) {
            index--;
            continue;
        }
        if (!p->full) {
            const size_t class_len = strlen(p->cls), name_len = p->name->len;
            char *full = arena_alloc(&vm->code, class_len + name_len + 2);
            memcpy(full, p->cls, class_len);
            full[class_len] = '.';
            memcpy(full + class_len + 1, p->name->s, name_len + 1);
            p->full = full;
        }
        if (name)
            *name = p->full;
        if (signature)
            *signature = p->sig;
        LEAVE(vm, true);
    }
    LEAVE(vm, false);
}

/* A function bound with hxl_bind_i32: one Int in, one Int out, nothing is lent. */
static bool run_host_i32(VM *vm, const HostFn *h, const Value *a, int n, Value *ret) {
    int32_t r = 0;
    if (n != 1 || a[0].t != V_INT)
        return vm_throw(vm, "%s expects an Int argument", h->name);
    /* it is not given the machine, but may know it by way of its data */
    const bool ok = h->one(h->ud, a[0].u.i, &r);
    if (vm->exiting || vm->hard)
        return throw_stopped(vm);
    if (!ok)
        return throw_host_failure(vm, h->name);
    *ret = INTV(r);
    return true;
}

/* Whether what a host function returned fits the declaration. A constructor has to give an object
 * of its own class. Only a Void or undeclared function may leave *out as it was. */
static bool result_fits(VM *vm, Proto *p, bool constructor, const HxlValue *out, Value r) {
    if (constructor)
        return is_obj(r, O_NATIVE) && !strcmp(AS(NativeO, r)->type->s, p->cls);
    if (!p->tags)
        return true;
    if (p->ret.kind == CORE_VOID)
        return r.t == V_NULL;
    return tag_accepts(vm, &p->ret, r) && !(out->kind == HXL_VOID && p->ret.kind);
}

/* Calls the host function behind p. a are the registers of the call, the receiver first; they are
 * roots for as long as it lasts. */
static bool run_host(VM *vm, Proto *p, Value *a, int n, Value *ret) {
    if (p->host < 0 && !try_resolve_host(vm, p))
        return vm_throw(vm, "Extern function %s.%s is not bound", p->cls, p->name->s);
    /* a copy: the function may bind others, which moves the table */
    HostFn h = vm->hosts[p->host - 1];
    if (h.late) { /* bound after compiling, which could not compare the two */
        const char *want = h.one ? "(Int) -> Int" : h.sig;
        if (want && p->sig && !same_signature(want, p->sig))
            return vm_throw(vm, "%s is declared as %s, the host provides %s", h.name, p->sig, want);
    }
    const bool constructor = !strcmp(p->name->s, "new");
    if (constructor) { /* the receiver does not exist yet */
        a++;
        n--;
    }
    if (h.one)
        return run_host_i32(vm, &h, a, n, ret);

    HxlValue argv[MAX_ARGS], out = {.kind = HXL_VOID};
    /* tags describe the parameters without the receiver, which is argument number 0 */
    const int self = p->is_method && !constructor ? 1 : 0;
    const int total = p->nargs - (constructor ? 1 : 0);
    if (total > MAX_ARGS)
        return vm_throw(vm, "%s has too many parameters", h.name);
    for (int i = n; i < total; i++)
        a[i] = NULLV;
    /* what the compiler could not see, values that came through Dynamic, is checked here */
    for (int i = self; p->tags && i < total; i++) {
        Tag *tag = &p->tags[i - self];
        if (!tag_accepts(vm, tag, a[i]))
            return vm_throw(vm, "%s: argument %d is %s, expected %s", h.name, i - self + 1,
                            value_name(vm, a[i]), tag_name(tag));
    }

    const uint32_t from = vm->nborrowed, scope = vm->scope;
    for (int i = 0; i < total; i++)
        argv[i] = lend(vm, a[i], p->tags && i >= self ? &p->tags[i - self] : NULL);
    vm->scope = from; /* the arguments, too, end only after it has returned */
    vm->diag = NULL;
    bool ok = h.fn(vm, h.ud, (size_t)total, argv, &out);

    Value r = NULLV;
    bool fits = true;
    if (ok && !vm->exiting && !vm->hard) {
        /* the result is taken before its scope ends */
        if (out.kind == HXL_STRING)
            make_room(vm, out.as.string.length);
        ok = take(vm, &out, &r);
        fits = !ok || result_fits(vm, p, constructor, &out, r);
        if (!fits)
            vm_throw(vm, "%s returned %s, expected %s", h.name,
                     out.kind == HXL_VOID ? "nothing" : value_name(vm, r),
                     constructor ? p->cls : tag_name(&p->ret));
    }
    scope_end(vm, from, vm->nborrowed);
    vm->scope = scope;
    if (!fits)
        return false;
    if (vm->exiting || vm->hard)
        return throw_stopped(vm);
    if (!ok)
        return throw_host_failure(vm, h.name);
    *ret = widen(&p->ret, r);
    return true;
}

/* Runs the host function behind an extern function of the program. False when it threw. */
bool host_call(VM *vm, Proto *p, Value *a, int n, Value *ret) {
    /* A host function that has given its reason to fail and then calls into the script once more
     * keeps that reason: what happens in between is saved here and put back. */
    char *outer = vm->fail;
    vm->fail = NULL;
    const bool failing = vm->has_failed;
    const int temps = vm->ntemps;
    if (failing)
        ROOT(vm, vm->failed);
    vm->has_failed = false;
    bool ok = run_host(vm, p, a, n, ret);
    mem_free(&vm->mem, vm->fail);
    vm->fail = outer;
    vm->has_failed = failing;
    if (failing)
        vm->failed = vm->temps[temps];
    vm->ntemps = temps;
    return ok;
}

/* ---- arrays, objects ---- */

/* The array h refers to. NULL, with a message, when it is something else. */
static Arr *array_of(VM *vm, const HxlValue *h) {
    Value v;
    if (!h || h->kind != HXL_ARRAY) {
        refuse(vm, "The value is not an array");
        return NULL;
    }
    return take(vm, h, &v) ? AS(Arr, v) : NULL;
}

bool hxl_array(HxlVM *vm, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!out)
        LEAVE(vm, refuse(vm, "No place for the result"));
    safe_point(vm);
    *out = lend(vm, OBJV(arr_new(vm, 0)), NULL);
    LEAVE(vm, true);
}

bool hxl_length(HxlVM *vm, const HxlValue *array, size_t *out) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    Arr *a = array_of(vm, array);
    if (!a)
        return false;
    if (out)
        *out = (size_t)a->n;
    return true;
}

bool hxl_at(HxlVM *vm, const HxlValue *array, size_t index, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER_IF(vm, !has_ref_room(vm));
    Arr *a = array_of(vm, array);
    if (!a || !out)
        LEAVE(vm, a ? refuse(vm, "No place for the result") : false);
    if (index >= (size_t)a->n)
        LEAVE(vm, refuse(vm, "Index %zu is outside of the array of length %d", index, a->n));
    *out = lend(vm, arr_get(a, index), NULL);
    LEAVE(vm, true);
}

bool hxl_put(HxlVM *vm, const HxlValue *array, size_t index, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    Arr *a = array_of(vm, array);
    Value v;
    if (!a || !value)
        return a ? refuse(vm, "No value was given") : false;
    /* storing in place needs no memory; copying a text, growing and widening the array do */
    const bool copies = value->kind == HXL_STRING, grows = index >= (size_t)a->cap;
    int tag = arr_tag(a);
    bool widen = tag && value->kind != (tag == V_INT ? HXL_INT : HXL_BOOL);
    ENTER_IF(vm, copies || grows || widen);
    if (index > (size_t)a->n)
        LEAVE(vm, refuse(vm, "Index %zu is outside of the array of length %d", index, a->n));
    if (widen)
        arr_unpack(vm, a);
    if (copies || grows)
        make_room(vm, (copies ? value->as.string.length : 0) +
                          (grows ? (size_t)a->n * 2 * sizeof(Value) : 0));
    if (!take(vm, value, &v))
        LEAVE(vm, false);
    if (index == (size_t)a->n)
        arr_push(vm, a, v);
    else
        arr_store(a, index, v);
    LEAVE(vm, true);
}

bool hxl_object(HxlVM *vm, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!out)
        LEAVE(vm, refuse(vm, "No place for the result"));
    safe_point(vm);
    *out = lend(vm, OBJV(anon_new(vm, 0)), NULL);
    LEAVE(vm, true);
}

bool hxl_create(HxlVM *vm, const char *class_name, size_t argc, const HxlValue *argv,
                HxlValue *out) {
    if (vm_closed(vm))
        return false;
    vm->has_thrown = false;
    ENTER(vm);
    if (!require_program(vm))
        LEAVE(vm, false);
    Class *c = class_name ? class_named(vm, class_name, strlen(class_name)) : NULL;
    if (!c || c->kind != CK_CLASS || !c->ctor || c->ctor->nargs > MAX_ARGS)
        LEAVE(vm, refuse(vm, "%.200s cannot be constructed", class_name ? class_name : ""));
    if (!out)
        LEAVE(vm, refuse(vm, "No place for the result"));
    Value v[MAX_ARGS + 1], r;
    int n = 1;
    if (!vm_start(vm))
        LEAVE(vm, vm->exiting ? refuse_ended(vm) : false);
    safe_point(vm);
    const uint32_t before = vm->nborrowed, scope = vm->scope;
    v[0] = OBJV(inst_new(vm, c));
    if (!take_arguments(vm, c->ctor, false, argc, argv, v, &n))
        LEAVE(vm, false);

    /* Nothing else holds the object when the constructor returns. Its reference is lent before the
     * call and kept while it runs, then it is a borrowed one like any other result. */
    HxlValue made = lend(vm, v[0], NULL);
    vm->refs[made.as.ref.slot].kept = true;
    vm->scope = vm->nborrowed;
    bool ok = guarded(vm, c->ctor, v, n, &r);
    vm->scope = scope;
    RefSlot *own = find_ref(vm, &made.as.ref);
    if (own)
        own->kept = false;
    if (vm->busy == 0)
        scope_end(vm, 0, before);
    if (ok && !vm->exiting)
        *out = made;
    LEAVE(vm, vm->exiting ? refuse_ended(vm) : ok);
}

/* A member of the instances of c, or NULL. A name that is no atom is no member of anything. */
static Entry *find_member(VM *vm, Class *c, const char *name) {
    Atom *a = c ? atom_find(vm->at, name) : NULL;
    return a ? table_get(&c->inst, a) : NULL;
}

/* The method behind a property: "get_" or "set_" and the name of the field. */
static Entry *find_property_method(VM *vm, Class *c, const char *prefix, const char *field) {
    Atom *a = c ? atom_find_prefixed(vm->at, prefix, field) : NULL;
    return a ? table_get(&c->inst, a) : NULL;
}

bool hxl_get(HxlVM *vm, const HxlValue *object, const char *field, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    vm->diag = NULL;
    Value v;
    Atom *name = field ? atom_find(vm->at, field) : NULL;
    /* The member is looked up ahead, because only a closure for a method needs memory of its own.
     * Whatever is wrong with the arguments is reported further down. */
    Class *c = NULL;
    Entry *e = NULL;
    if (object && object->kind >= HXL_ARRAY && name && take(vm, object, &v) && !is_obj(v, O_ANON)) {
        c = class_of(vm, v);
        if (c)
            e = table_get(&c->inst, name);
    }
    ENTER_IF(vm, !has_ref_room(vm) || (e && e->kind == E_METHOD));
    if (!object || !field || !out || object->kind < HXL_ARRAY)
        LEAVE(vm, refuse(vm, "hxl_get needs an object, a name and a place for the result"));
    if (!take(vm, object, &v))
        LEAVE(vm, false);
    if (is_obj(v, O_ANON)) {
        Value *p = name ? anon_get(AS(AnonO, v), name) : NULL;
        if (!p)
            LEAVE(vm, refuse(vm, "The structure has no field %.200s", field));
        *out = lend(vm, *p, NULL);
        LEAVE(vm, true);
    }
    c = class_of(vm, v);
    if (e && e->kind == E_FIELD_ && is_obj(v, O_INST)) {
        *out = lend(vm, AS(Inst, v)->f[e->idx], c->ftags ? &c->ftags[e->idx] : NULL);
        LEAVE(vm, true);
    }
    if (e && e->kind == E_METHOD) {
        safe_point(vm);
        FuncO *f = func_new(vm, e->p, 0);
        f->self = v;
        f->bound = true;
        *out = lend(vm, OBJV(f), NULL);
        LEAVE(vm, true);
    }
    Entry *getter = find_property_method(vm, c, "get_", field);
    if (!getter || getter->kind != E_METHOD)
        LEAVE(vm, refuse(vm, "%.200s has no field %.200s", value_name(vm, v), field));
    vm->mem.oom = old_; /* the call has a recovery point of its own */
    return call_checked(vm, getter->p, v, 0, NULL, out);
}

bool hxl_set(HxlVM *vm, const HxlValue *object, const char *field, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    /* a structure may grow by the field */
    ENTER_IF(vm, !object || !value || value->kind == HXL_STRING || object->kind == HXL_OBJECT);
    Value o, v;
    if (!object || !field || !value || object->kind < HXL_ARRAY)
        LEAVE(vm, refuse(vm, "hxl_set needs an object, a name and a value"));
    if (value->kind == HXL_STRING)
        make_room(vm, value->as.string.length);
    if (!take(vm, object, &o) || !take(vm, value, &v))
        LEAVE(vm, false);
    if (is_obj(o, O_ANON)) {
        if (!utf8_valid(field, strlen(field)))
            LEAVE(vm, refuse(vm, "The name of a field is not valid UTF-8"));
        anon_set(vm, AS(AnonO, o), atom(vm->at, field), v);
        LEAVE(vm, true);
    }
    Class *c = class_of(vm, o);
    Entry *e = find_member(vm, c, field);
    if (e && e->kind == E_FIELD_ && is_obj(o, O_INST)) {
        if (c->ftags && !tag_accepts(vm, &c->ftags[e->idx], v))
            LEAVE(vm, refuse(vm, "%.200s.%.200s is %s and cannot hold %s", c->name->s, field,
                             c->ftypes[e->idx], value_name(vm, v)));
        AS(Inst, o)->f[e->idx] = c->ftags ? widen(&c->ftags[e->idx], v) : v;
        LEAVE(vm, true);
    }
    Entry *setter = find_property_method(vm, c, "set_", field);
    if (!setter || setter->kind != E_METHOD)
        LEAVE(vm, refuse(vm, "%.200s has no variable %.200s", value_name(vm, o), field));
    vm->mem.oom = old_; /* the call has a recovery point of its own */
    return call_checked(vm, setter->p, o, 1, value, NULL);
}

const char *hxl_class(HxlVM *vm, const HxlValue *object) {
    Value v;
    if (vm_closed(vm) || !object || object->kind < HXL_ARRAY)
        return NULL;
    vm->diag = NULL;
    if (!take(vm, object, &v))
        return NULL;
    if (is_obj(v, O_ENUM))
        return AS(EnumV, v)->c->en->name->s;
    if (is_obj(v, O_NATIVE))
        return AS(NativeO, v)->type->s;
    Class *c = class_of(vm, v);
    return c ? c->name->s : NULL;
}

/* ---- enum values, keys, bytes ---- */

/* The enum value h refers to. NULL, with a message, when it is something else. */
static EnumV *enum_of(VM *vm, const HxlValue *h) {
    Value v;
    if (!h || h->kind != HXL_OTHER) {
        refuse(vm, "The value is not an enum value");
        return NULL;
    }
    if (!take(vm, h, &v))
        return NULL;
    if (!is_obj(v, O_ENUM)) {
        refuse(vm, "The value is not an enum value");
        return NULL;
    }
    return AS(EnumV, v);
}

const char *hxl_enum(HxlVM *vm, const HxlValue *value, size_t *index, size_t *count) {
    if (vm_closed(vm))
        return NULL;
    vm->diag = NULL;
    EnumV *e = enum_of(vm, value);
    if (!e)
        return NULL;
    if (index)
        *index = (size_t)e->c->index;
    if (count)
        *count = (size_t)e->c->n;
    return e->c->name->s;
}

bool hxl_enum_get(HxlVM *vm, const HxlValue *value, size_t index, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER_IF(vm, !has_ref_room(vm));
    EnumV *e = enum_of(vm, value);
    if (!e || !out)
        LEAVE(vm, e ? refuse(vm, "No place for the result") : false);
    if (index >= (size_t)e->c->n)
        LEAVE(vm, refuse(vm, "%.200s has %d parameters, there is no number %zu", e->c->name->s,
                         e->c->n, index));
    /* one made by reflection may lack optional parameters */
    *out = lend(vm, index < (size_t)e->n ? e->a[index] : NULLV,
                e->c->tags ? &e->c->tags[index] : NULL);
    LEAVE(vm, true);
}

/* The one value of a constructor without parameters. Made on first use, then shared by the whole
 * program. The collector treats Ctor.single as a root. */
static Value ctor_single(VM *vm, Ctor *ctor) {
    if (ctor->single.t == V_NULL) {
        EnumV *e = (EnumV *)vm_alloc(vm, sizeof *e, O_ENUM);
        e->c = ctor;
        ctor->single = OBJV(e);
    }
    return ctor->single;
}

bool hxl_enum_create(HxlVM *vm, const char *name, size_t argc, const HxlValue *argv,
                     HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!require_program(vm))
        LEAVE(vm, false);
    const char *dot = name ? strrchr(name, '.') : NULL;
    if (!dot || !out)
        LEAVE(vm, dot ? refuse(vm, "No place for the result")
                      : refuse(vm, "Enum values are made by a name such as \"Shape.Circle\""));
    Class *c = class_named(vm, name, (size_t)(dot - name));
    Ctor *ctor = NULL;
    for (int i = 0; c && c->kind == CK_ENUM && i < c->nctors; i++) {
        if (!strcmp(c->ctors[i]->name->s, dot + 1))
            ctor = c->ctors[i];
    }
    if (!ctor)
        LEAVE(vm, refuse(vm, "Unknown enum value %.200s", name));
    if (argc && !argv)
        LEAVE(vm, refuse(vm, "Arguments are missing"));

    /* only optional parameters may be left out */
    bool fits = argc <= (size_t)ctor->n;
    for (int i = (int)(fits ? argc : 0); fits && i < ctor->n; i++)
        fits = ctor->opt && ctor->opt[i];
    if (!fits)
        LEAVE(vm, refuse(vm, "Wrong number of arguments: %d expected, %zu given", ctor->n, argc));
    make_room(vm, text_bytes(argc, argv));
    if (!ctor->args) {
        *out = lend(vm, ctor_single(vm, ctor), NULL);
        LEAVE(vm, true);
    }

    EnumV *e = (EnumV *)vm_alloc(vm, sizeof *e + sizeof(Value) * (size_t)ctor->n, O_ENUM);
    e->c = ctor;
    for (int i = 0; i < ctor->n; i++) {
        Value arg = NULLV;
        if ((size_t)i < argc) {
            if (!take(vm, &argv[i], &arg))
                LEAVE(vm, false);
            Tag *tag = ctor->tags ? &ctor->tags[i] : NULL;
            if (tag && !tag_accepts(vm, tag, arg))
                LEAVE(vm,
                      refuse(vm,
                             "Argument type does not match %.200s: argument %d is %s, expected %s",
                             name, i + 1, value_name(vm, arg), tag_name(tag)));
            if (tag)
                arg = widen(tag, arg);
        }
        e->a[e->n++] = arg; /* the collector looks at n values only */
    }
    *out = lend(vm, OBJV(e), NULL);
    LEAVE(vm, true);
}

bool hxl_keys(HxlVM *vm, const HxlValue *object, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    Value v;
    if (!object || !out || object->kind < HXL_ARRAY)
        LEAVE(vm, refuse(vm, "hxl_keys needs a map or an object and a place for the result"));
    if (!take(vm, object, &v))
        LEAVE(vm, false);
    safe_point(vm);
    Arr *a = keys_of(vm, v);
    if (!a)
        LEAVE(vm, refuse(vm, "%.200s has no keys", value_name(vm, v)));
    *out = lend(vm, OBJV(a), NULL);
    LEAVE(vm, true);
}

/* An object of this class has the variables length and b, the latter holding an O_BYTES. */
static const char bytes_class[] = "haxe.io.Bytes";

bool hxl_blob(HxlVM *vm, const void *data, size_t size, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!require_program(vm))
        LEAVE(vm, false);
    Class *c = class_named(vm, bytes_class, sizeof bytes_class - 1);
    if (!c || c->nfields != 2)
        LEAVE(vm, refuse(vm, "The program does not use %s", bytes_class));
    if (!out || size > INT32_MAX - 64)
        LEAVE(vm, refuse(vm, out ? "Too many bytes" : "No place for the result"));
    make_room(vm, size);
    BytesO *bytes = bytes_new(vm, (int)size); /* zeroes */
    if (data && size)
        memcpy(bytes->b, data, size);
    Inst *blob = inst_new(vm, c);
    Entry *length = find_member(vm, c, "length"), *b = find_member(vm, c, "b");
    if (!length || !b)
        LEAVE(vm, refuse(vm, "The program does not use %s", bytes_class));
    blob->f[length->idx] = INTV((int32_t)size);
    blob->f[b->idx] = OBJV(bytes);
    *out = lend(vm, OBJV(blob), NULL);
    LEAVE(vm, true);
}

void *hxl_blob_data(HxlVM *vm, const HxlValue *bytes, size_t *size) {
    Value v;
    if (vm_closed(vm))
        return NULL;
    vm->diag = NULL;
    if (!bytes || bytes->kind != HXL_OBJECT) {
        refuse(vm, "The value is not %s", bytes_class);
        return NULL;
    }
    if (!take(vm, bytes, &v))
        return NULL;
    Entry *d = is_obj(v, O_INST) && !strcmp(AS(Inst, v)->cls->name->s, bytes_class)
                   ? find_member(vm, AS(Inst, v)->cls, "b")
                   : NULL;
    if (!d || !is_obj(AS(Inst, v)->f[d->idx], O_BYTES)) {
        refuse(vm, "The value is not %s", bytes_class);
        return NULL;
    }
    BytesO *b = AS(BytesO, AS(Inst, v)->f[d->idx]);
    static uint8_t none[1]; /* an address for empty bytes: NULL stands for a failure */
    if (size)
        *size = (size_t)b->n;
    return b->b ? b->b : none;
}

/* ---- static variables ---- */

/* The entry of a static variable. Runs the initializers first, without which it has no value. NULL,
 * with a message, when there is no such variable or an initializer has failed. */
static Entry *resolve_variable(VM *vm, const char *name) {
    if (!require_program(vm))
        return NULL;
    Entry *e = static_entry(vm, name, false, NULL);
    if (!e) {
        refuse(vm, "Unknown variable %.200s", name ? name : "");
        return NULL;
    }
    if (vm_start(vm))
        return e;
    if (vm->exiting)
        refuse_ended(vm);
    return NULL;
}

/* "Main.score" where there is no variable but a function "Main.get_score": writes the name of the
 * function to full. */
static bool find_accessor(VM *vm, const char *name, const char *prefix, char *full, size_t cap) {
    const char *dot = name && vm->pr.compiled ? strrchr(name, '.') : NULL;
    if (!dot || static_entry(vm, name, false, NULL))
        return false;
    const int n = snprintf(full, cap, "%.*s.%s%s", (int)(dot - name), name, prefix, dot + 1);
    return n > 0 && (size_t)n < cap && static_entry(vm, full, true, NULL);
}

bool hxl_get_static(HxlVM *vm, const char *name, HxlValue *out) {
    if (vm_closed(vm))
        return false;
    char get[512];
    if (find_accessor(vm, name, "get_", get, sizeof get))
        return hxl_call(vm, get, 0, NULL, out);
    ENTER_IF(vm, !vm->pr.inited || !has_ref_room(vm));
    Entry *e = resolve_variable(vm, name);
    if (!e || !out)
        LEAVE(vm, e ? refuse(vm, "No place for the result") : false);
    *out = lend(vm, vm->pr.globals[e->idx], &vm->pr.gtags[e->idx]);
    LEAVE(vm, true);
}

bool hxl_set_static(HxlVM *vm, const char *name, const HxlValue *value) {
    if (vm_closed(vm))
        return false;
    char set[512];
    if (value && find_accessor(vm, name, "set_", set, sizeof set))
        return hxl_call(vm, set, 1, value, NULL);
    ENTER_IF(vm, !vm->pr.inited || !value || value->kind == HXL_STRING);
    Entry *e = resolve_variable(vm, name);
    Value v;
    if (!e || !value)
        LEAVE(vm, e ? refuse(vm, "No value was given") : false);
    if (value->kind == HXL_STRING)
        make_room(vm, value->as.string.length);
    if (!take(vm, value, &v))
        LEAVE(vm, false);
    if (!tag_accepts(vm, &vm->pr.gtags[e->idx], v))
        LEAVE(vm, refuse(vm, "%.200s is %s and cannot hold %s", name,
                         vm->pr.gtypes[e->idx] ? vm->pr.gtypes[e->idx] : "of another type",
                         value_name(vm, v)));
    vm->pr.globals[e->idx] = widen(&vm->pr.gtags[e->idx], v);
    LEAVE(vm, true);
}

/* ---- host objects ---- */

bool hxl_native(HxlVM *vm, const char *class_name, void *pointer, HxlDrop drop, void *user_data,
                HxlValue *out) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!class_name || !*class_name || !out)
        LEAVE(vm, refuse(vm, "hxl_native needs the name of a class and a place for the result"));
    safe_point(vm);
    NativeO *o = (NativeO *)vm_alloc(vm, sizeof *o, O_NATIVE);
    o->type = atom(vm->at, class_name);
    *out = lend(vm, OBJV(o), NULL);
    /* From here on the pointer belongs to the object. Before that memory may have run out, and drop
     * must not run for a call that has failed. */
    o->p = pointer;
    o->drop = drop;
    o->ud = user_data;
    LEAVE(vm, true);
}

void *hxl_pointer(HxlVM *vm, const HxlValue *native, const char *class_name) {
    Value v;
    if (vm_closed(vm))
        return NULL;
    vm->diag = NULL;
    if (!native || native->kind != HXL_NATIVE) {
        refuse(vm, "The value is not a host object");
        return NULL;
    }
    if (!take(vm, native, &v))
        return NULL;
    const Atom *type = AS(NativeO, v)->type;
    bool fits = !class_name || !strcmp(type->s, class_name);
    if (!fits && vm->pr.compiled) {
        /* the name of a base class will do as well */
        for (Class *c = class_named(vm, type->s, type->len); c && !fits; c = c->super)
            fits = !strcmp(c->name->s, class_name);
    }
    if (!fits) {
        refuse(vm, "The host object is %.200s, expected %.200s", AS(NativeO, v)->type->s,
               class_name);
        return NULL;
    }
    return AS(NativeO, v)->p;
}

/* ---- modules, limits, output ---- */

bool hxl_source(HxlVM *vm, const char *filename, const char *source, size_t length) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    if (!filename || !*filename)
        LEAVE(vm, refuse(vm, "hxl_source needs a file name"));
    int at = 0;
    while (at < vm->nsources && strcmp(vm->sources[at].path, filename))
        at++;
    if (!source) {
        if (at == vm->nsources)
            LEAVE(vm, refuse(vm, "There is no module %.200s", filename));
        mem_free(&vm->mem, vm->sources[at].path);
        mem_free(&vm->mem, vm->sources[at].text);
        vm->sources[at] = vm->sources[--vm->nsources];
        LEAVE(vm, true);
    }

    /* everything that can fail comes before the first change */
    if (at == vm->nsources)
        vm->sources =
            mem_realloc(&vm->mem, vm->sources, sizeof *vm->sources * (size_t)(vm->nsources + 1));
    char *text = mem_alloc(&vm->mem, length + 1);
    memcpy(text, source, length);
    text[length] = 0;
    if (at == vm->nsources) {
        char *path = alloc_after(vm, text, strlen(filename) + 1);
        memcpy(path, filename, strlen(filename) + 1);
        vm->sources[vm->nsources++] = (HostSource){path, NULL, 0};
    }
    mem_free(&vm->mem, vm->sources[at].text);
    vm->sources[at].text = text;
    vm->sources[at].len = length;
    LEAVE(vm, true);
}

/* FileLoader.read for programs of the host: first the modules of hxl_source, then the resolver,
 * whose text is borrowed until the compilation ends. */
bool host_source(void *ud, Compiler *c, const char *path, const char **text, size_t *len) {
    VM *vm = ud;
    for (int i = 0; i < vm->nsources; i++) {
        const HostSource *source = &vm->sources[i];
        if (!strcmp(source->path, path)) {
            *text = arena_strndup(&c->k->arena, source->text, source->len);
            *len = source->len;
            return true;
        }
    }
    if (!vm->resolve)
        return false;
    *len = 0;
    *text = vm->resolve(vm->resolve_ud, path, len);
    return *text != NULL;
}

void hxl_resolver(HxlVM *vm, HxlResolve fn, void *user_data) {
    if (!vm)
        return;
    vm->resolve = fn;
    vm->resolve_ud = user_data;
}

/* Letters, digits, "_", "-" and ".", not starting with a digit. */
static bool is_flag_name(const char *name, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const char c = name[i];
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = i > 0 && c >= '0' && c <= '9';
        if (!letter && !digit && c != '_' && c != '-' && c != '.')
            return false;
    }
    return n > 0;
}

/* The flags are kept as "name=value". */
bool hxl_define(HxlVM *vm, const char *name, const char *value) {
    if (vm_closed(vm))
        return false;
    ENTER(vm);
    const size_t n = name ? strlen(name) : 0;
    if (!is_flag_name(name, n))
        LEAVE(vm, refuse(vm, "hxl_define needs a name such as \"debug\""));
    int at = 0;
    while (at < vm->ndefines && (strncmp(vm->defines[at], name, n) || vm->defines[at][n] != '='))
        at++;
    if (!value) {
        if (at == vm->ndefines)
            LEAVE(vm, refuse(vm, "There is no flag %.200s", name));
        mem_free(&vm->mem, vm->defines[at]);
        vm->defines[at] = vm->defines[--vm->ndefines];
        LEAVE(vm, true);
    }

    if (!*value)
        value = "1";
    const size_t value_len = strlen(value);
    /* everything that can fail comes before the first change */
    if (at == vm->ndefines)
        vm->defines =
            mem_realloc(&vm->mem, vm->defines, sizeof *vm->defines * (size_t)(vm->ndefines + 1));
    char *text = mem_alloc(&vm->mem, n + value_len + 2);
    memcpy(text, name, n);
    text[n] = '=';
    memcpy(text + n + 1, value, value_len + 1);
    if (at == vm->ndefines)
        vm->defines[vm->ndefines++] = NULL;
    mem_free(&vm->mem, vm->defines[at]);
    vm->defines[at] = text;
    LEAVE(vm, true);
}

/* Bytes come in, the machine counts in values. 0 selects the default. */
bool hxl_configure_stack(HxlVM *vm, size_t initial_bytes, size_t maximum_bytes) {
    if (vm_closed(vm))
        return false;
    if (vm->stack || vm->busy || vm->building)
        return refuse(vm, "Configure the stack before the first execution");
    size_t limit = maximum_bytes ? maximum_bytes / sizeof(Value) : STACK_VALUES;
    size_t start = initial_bytes ? initial_bytes / sizeof(Value) : STACK_INITIAL;
    if (!initial_bytes && start > limit)
        start = limit;
    if (initial_bytes % sizeof(Value) || maximum_bytes % sizeof(Value) || start < 128 ||
        start > limit || limit > INT32_MAX / 2 ||
        limit > (SIZE_MAX - sizeof(MemHdr) - sizeof(StackBlock)) / sizeof(Value))
        return refuse(vm, "Invalid initial or maximum stack size");
    int worker = maximum_bytes ? (int)limit : THREAD_VALUES;
    vm->stack_config = (StackConfig){(int)start, (int)limit, worker, !initial_bytes};
    vm->diag = NULL;
    return true;
}

void hxl_limit_memory(HxlVM *vm, size_t bytes) {
    if (!vm)
        return;
    /* During reload both machines are charged to the same budget. */
    Mem *budget = &vm->mem;
    while (budget->up)
        budget = budget->up;
    budget->limit = bytes;
    if (bytes && budget->used >= bytes) {
        for (Mem *m = &vm->mem; m; m = m->up) {
            if (m->reclaim)
                m->reclaim(m);
        }
    }
}

bool hxl_permissions(HxlVM *vm, unsigned flags) {
    if (vm_closed(vm))
        return false;
    if (vm->busy || vm->building)
        return refuse(vm, "Set permissions while the VM is idle");
    if (flags & ~(unsigned)HXL_ALL_PERMISSIONS)
        return refuse(vm, "Unknown permission flag");
    vm->permissions = flags;
    return true;
}

void hxl_limit_steps(HxlVM *vm, uint64_t steps) {
    if (vm)
        vm->max_steps = steps ? steps : UINT64_MAX;
}

HxlUsage hxl_usage(const HxlVM *vm) {
    HxlUsage u = {0};
    if (!vm)
        return u;
    u.memory = vm->mem.used;
    u.peak_memory = vm->mem.peak;
    u.steps = vm->steps;
    u.collections = (uint64_t)vm->gcs;
    for (uint32_t i = 0; i < vm->nrefs; i++)
        u.references += vm->refs[i].live;
    return u;
}

/* Whether the root block of the main stack may be exchanged: only while nothing runs, for a size
 * nobody has chosen, and without a limit that the larger block could use up. */
static bool can_replace_root(const VM *vm) {
    const StackBlock *root = vm->stack;
    return root && !root->prev && !vm->busy && !vm->nframes && !vm->threads &&
           vm->stack_config.automatic && !vm->mem.limit && !vm->mem.up &&
           root->capacity < STACK_RETAIN;
}

/* Makes the largest spare block of at most STACK_RETAIN values the root of the main stack, when it
 * is larger than the present one. */
static void adopt_spare_root(VM *vm) {
    StackBlock *old = vm->stack;
    StackBlock **pick = NULL; /* the link that leads to the block */
    int best = old->capacity;
    for (StackBlock **it = &vm->spare_blocks; *it; it = &(*it)->prev) {
        int size = (*it)->capacity;
        if (size > best && size <= STACK_RETAIN && size <= old->limit) {
            best = size;
            pick = it;
        }
    }
    if (!pick)
        return;
    StackBlock *root = *pick;
    *pick = root->prev;
    root->prev = NULL;
    root->first = root->origin = root->safe = 0;
    root->limit = old->limit;
    vm->stack = root;
    vm_stack_free(vm, old);
}

/* Explicit collection drops the spare list. If a deep call has already
 * paid for a larger block, retain one as the idle main stack instead of
 * allocating it again on the next call. Never move a live register window
 * or change a user-selected root size. Pressure reclamation only trims. */
static void compact_stack(VM *vm) {
    if (can_replace_root(vm))
        adopt_spare_root(vm);
    vm_stack_trim(&vm->mem);
}

static bool collect(VM *vm) {
    ENTER(vm);
    compact_stack(vm);
    vm_gc(vm);
    mem_drop_arrays(&vm->mem);
    LEAVE(vm, true);
}

void hxl_collect(HxlVM *vm) {
    if (!vm_closed(vm) && !vm->gc_off)
        collect(vm);
}

/* The output of the machine in the form the host wants: file number 2 is the error stream. */
static void put_out(void *ud, const char *s, size_t n, int fd) {
    VM *vm = ud;
    vm->host_out(vm->host_out_ud, s, n, fd == 2);
}

void hxl_output(HxlVM *vm, HxlOutput fn, void *user_data) {
    if (!vm)
        return;
    vm->host_out = fn;
    vm->host_out_ud = user_data;
    vm->out = fn ? put_out : NULL;
    vm->out_ud = vm;
}
