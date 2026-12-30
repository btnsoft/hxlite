/* More built-in functions, see natives.c for what they can rely on: bytes, the bits of floating
 * point numbers, dates, embedded resources, metadata and the helpers of EReg. The regular
 * expressions themselves are in regex.c.
 *
 * The library checks positions and lengths where it needs an exception of its own. What gets here
 * is checked again, so that no value that came through Dynamic reaches memory outside a block.
 *
 * Prefixes: b_ haxe.io.RawBytes, f_ FPHelper, d_ Date, re_ EReg, res_ haxe.Resource. */
#include "vm.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define FN(name) static bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret
#define ARG(i) (1 << (i)) /* for NOT_NULL */
#define BYTES(i) AS(BytesO, a[i])
/* A compiled regular expression is a block of bytes as well, but not one for the program. */
#define NEED_BYTES(i)                                                                              \
    do {                                                                                           \
        if (!is_obj(a[i], O_BYTES) || BYTES(i)->regex)                                             \
            return vm_throw(vm, "Null Access");                                                    \
    } while (0)
#define NEED_INT(i)                                                                                \
    do {                                                                                           \
        if (a[i].t != V_INT && a[i].t != V_FLOAT)                                                  \
            return vm_unexpected(vm, a[i], "int");                                                 \
    } while (0)

/* Both give 0 for what is not a number. */
static int as_int(Value v) {
    return v.t == V_INT ? v.u.i : v.t == V_FLOAT ? hx_f2i(v.u.f) : 0;
}

static double as_num(Value v) {
    return v.t == V_INT ? v.u.i : v.t == V_FLOAT ? v.u.f : 0.0;
}

/* ---- embedded data ----
 *
 * The files given with -resource and those that macros add. They live in the arena of the program:
 * replacing one leaves the old bytes there until the program ends. */

struct Resource *resource_named(VM *vm, const char *name) {
    for (int i = 0; i < vm->pr.nres; i++) {
        if (!strcmp(vm->pr.res[i].name, name))
            return &vm->pr.res[i];
    }
    return NULL;
}

/* Adds or replaces a resource. The name and the data are copied: both driver input and macro data
 * must outlive their original buffers. */
void resource_store(VM *vm, const char *name, const uint8_t *data, int length) {
    struct Resource *r = resource_named(vm, name);
    if (!r) {
        if (vm->pr.nres == vm->pr.cres) {
            struct Resource *old = vm->pr.res;
            vm->pr.cres = vm->pr.cres ? vm->pr.cres * 2 : 8;
            vm->pr.res = arena_alloc(&vm->code, sizeof *r * (size_t)vm->pr.cres);
            if (old)
                memcpy(vm->pr.res, old, sizeof *r * (size_t)vm->pr.nres);
        }
        r = &vm->pr.res[vm->pr.nres++];
        r->name = arena_strndup(&vm->code, name, strlen(name));
    }
    r->n = length;
    r->b = arena_alloc(&vm->code, (size_t)length + 1);
    if (length)
        memcpy(r->b, data, (size_t)length);
}

/* An array in the VM to with the names in from. They come in the order of the reference, which
 * keeps them in a hash table: from its last slot to the first. */
Value resource_names(VM *from, VM *to) {
    Arr *names = arr_new(to, 0);
    ROOT(to, OBJV(names));
    uint32_t slots = 16;
    while (from->pr.nres > (int)slots * 2)
        slots *= 2;
    for (uint32_t slot = slots; slot-- > 0;) {
        for (int i = 0; i < from->pr.nres; i++) {
            const char *name = from->pr.res[i].name;
            if (((uint32_t)order_hash_str(name, strlen(name)) & (slots - 1)) == slot)
                arr_push(to, names, OBJV(str_new(to, name, strlen(name))));
        }
    }
    to->ntemps--;
    return OBJV(names);
}

/* A copy in the VM to, null when there is no such resource. */
Value resource_data(VM *from, VM *to, const char *name) {
    struct Resource *r = resource_named(from, name);
    if (!r)
        return NULLV;
    BytesO *copy = bytes_new(to, r->n);
    if (r->n)
        memcpy(copy->b, r->b, (size_t)r->n);
    return OBJV(copy);
}

FN(res_names) {
    UNUSED;
    *ret = resource_names(vm, vm);
    return true;
}

FN(res_raw) {
    UNUSED;
    *ret = is_obj(a[0], O_STR) ? resource_data(vm, vm, AS(Str, a[0])->s) : NULLV;
    return true;
}

/* haxe.macro.Context.flags: the names and values given with -D. */
FN(build_flags) {
    UNUSED;
    Arr *flags = arr_new(vm, vm->pr.nflags);
    ROOT(vm, OBJV(flags));
    for (int i = 0; i < vm->pr.nflags; i++)
        arr_push(vm, flags, OBJV(str_new(vm, vm->pr.flags[i], strlen(vm->pr.flags[i]))));
    vm->ntemps--;
    *ret = OBJV(flags);
    return true;
}

/* ---- bytes ----
 *
 * haxe.io.RawBytes is the block behind haxe.io.Bytes. What lies outside of it is answered with null
 * or false, and the library throws OutsideBounds. */

/* A block of n zeros. The byte after them is not part of it. */
BytesO *bytes_new(VM *vm, int n) {
    BytesO *o = (BytesO *)vm_alloc(vm, sizeof *o, O_BYTES);
    o->b = mem_alloc(&vm->mem, (size_t)n + 1);
    memset(o->b, 0, (size_t)n + 1);
    o->n = n;
    vm->bytes += (size_t)n;
    return o;
}

/* Written so that at + len is never computed: it could overflow. */
static bool is_inside(BytesO *b, int at, int len) {
    return at >= 0 && len >= 0 && at <= b->n - len;
}

FN(b_alloc) {
    UNUSED;
    NEED_INT(0);
    int length = as_int(a[0]);
    if (length < 0)
        return vm_throw(vm, "Invalid length");
    vm_room(vm, (size_t)length + 256);
    *ret = OBJV(bytes_new(vm, length));
    return true;
}

FN(b_len) {
    UNUSED;
    NEED_BYTES(0);
    *ret = INTV(BYTES(0)->n);
    return true;
}

FN(b_get) {
    UNUSED;
    NEED_BYTES(0);
    NEED_INT(1);
    int i = as_int(a[1]);
    if (!is_inside(BYTES(0), i, 1))
        return true;
    *ret = INTV(BYTES(0)->b[i]);
    return true;
}

FN(b_set) {
    UNUSED;
    NEED_BYTES(0);
    NEED_INT(1);
    NEED_INT(2);
    int i = as_int(a[1]);
    *ret = BOOLV(is_inside(BYTES(0), i, 1));
    if (ret->u.i)
        BYTES(0)->b[i] = (uint8_t)as_int(a[2]);
    return true;
}

/* read(position, size): up to four bytes as a number, the lowest first. */
FN(b_read) {
    UNUSED;
    NEED_BYTES(0);
    int at = as_int(a[1]), size = as_int(a[2]);
    if (a[1].t == V_NULL || size < 1 || size > 4 || !is_inside(BYTES(0), at, size))
        return true;
    uint32_t value = 0;
    while (size--)
        value = value << 8 | BYTES(0)->b[at + size];
    *ret = INTV((int32_t)value);
    return true;
}

/* write(position, size, value): the other way round. What still fits is written even when the end
 * comes too early and the result is false. */
FN(b_write) {
    UNUSED;
    NEED_BYTES(0);
    int at = as_int(a[1]), size = as_int(a[2]);
    bool given = a[1].t != V_NULL && a[3].t != V_NULL;
    bool ok = given && is_inside(BYTES(0), at, size);
    uint32_t value = (uint32_t)as_int(a[3]);
    for (int i = 0; given && at >= 0 && i < size && at < BYTES(0)->n - i; i++, value >>= 8)
        BYTES(0)->b[at + i] = (uint8_t)value;
    *ret = BOOLV(ok);
    return true;
}

/* blit(position, source, source position, length) */
FN(b_blit) {
    UNUSED;
    NOT_NULL(ARG(1) | ARG(3) | ARG(4));
    NEED_BYTES(0);
    NEED_BYTES(2);
    int at = as_int(a[1]), from = as_int(a[3]), length = as_int(a[4]);
    bool ok = is_inside(BYTES(0), at, length) && is_inside(BYTES(2), from, length);
    if (ok && length)
        memmove(BYTES(0)->b + at, BYTES(2)->b + from, (size_t)length);
    *ret = BOOLV(ok);
    return true;
}

/* fill(position, length, value) */
FN(b_fill) {
    UNUSED;
    NOT_NULL(ARG(1) | ARG(2) | ARG(3));
    NEED_BYTES(0);
    int at = as_int(a[1]), length = as_int(a[2]);
    bool ok = is_inside(BYTES(0), at, length);
    if (ok && length)
        memset(BYTES(0)->b + at, as_int(a[3]) & 255, (size_t)length);
    *ret = BOOLV(ok);
    return true;
}

FN(b_cmp) {
    UNUSED;
    NEED_BYTES(0);
    NEED_BYTES(1);
    /* the first difference decides, and without one the shorter block comes first */
    int left = BYTES(0)->n, right = BYTES(1)->n;
    int common = left < right ? left : right;
    int order = common ? memcmp(BYTES(0)->b, BYTES(1)->b, (size_t)common) : 0;
    if (!order)
        order = (left > right) - (left < right);
    *ret = INTV((order > 0) - (order < 0));
    return true;
}

/* Bytes.getString copies the requested bytes, including a cut UTF-8 sequence.
 * Only Bytes.toString checks that the entire block is valid text. */
FN(b_str) {
    UNUSED;
    NOT_NULL(ARG(1) | ARG(2));
    NEED_BYTES(0);
    int at = as_int(a[1]), length = as_int(a[2]);
    if (!is_inside(BYTES(0), at, length))
        return true;
    *ret = OBJV(str_from_bytes(vm, BYTES(0)->b + at, (size_t)length));
    return true;
}

FN(b_valid) {
    UNUSED;
    NEED_BYTES(0);
    *ret = BOOLV(utf8_valid((const char *)BYTES(0)->b, (size_t)BYTES(0)->n));
    return true;
}

FN(b_of) {
    UNUSED;
    if (!is_obj(a[0], O_STR) && !is_obj(a[0], O_NATIVE_STRING))
        return vm_unexpected(vm, a[0], "string");
    Str *s = AS(Str, a[0]);
    BytesO *b = bytes_new(vm, (int)s->len);
    memcpy(b->b, s->s, s->len);
    *ret = OBJV(b);
    return true;
}

FN(b_put) {
    UNUSED;
    NEED_BYTES(0);
    vm_put(vm, (char *)BYTES(0)->b, (size_t)BYTES(0)->n, as_int(a[1]) == 2 ? 2 : 1);
    return true;
}

/* Buffer arguments may arrive through Dynamic. Check before mutating the buffer. */
FN(b_as_int) {
    UNUSED;
    if (a[0].t != V_INT && a[0].t != V_FLOAT)
        return vm_unexpected(vm, a[0], "int");
    *ret = INTV(as_int(a[0]));
    return true;
}

FN(b_as_index) {
    if (!b_as_int(vm, a, n, ret))
        return false;
    /* A large Dynamic Float must not wrap to a valid position in a short buffer. */
    if (a[0].t == V_FLOAT && isfinite(a[0].u.f) && fabs(a[0].u.f) >= 2147483648.0)
        *ret = INTV(-1);
    return true;
}

FN(b_as_number) {
    UNUSED;
    if (a[0].t != V_INT && a[0].t != V_FLOAT)
        return vm_unexpected(vm, a[0], "number");
    *ret = a[0];
    return true;
}

FN(b_instance) {
    UNUSED;
    return is_obj(a[0], O_INST) || vm_unexpected(vm, a[0], "instance");
}

/* An instance of haxe.io.Bytes, as opposed to the block in it. */
static bool is_bytes(Value v) {
    if (!is_obj(v, O_INST))
        return false;
    for (Class *c = AS(Inst, v)->cls; c; c = c->super) {
        if (!strcmp(c->name->s, "haxe.io.Bytes"))
            return true;
    }
    return false;
}

FN(b_check_bytes) {
    UNUSED;
    if (is_bytes(a[0]))
        return true;
    return vm_unexpected(vm, a[0], "string");
}

/* What new Bytes(length, data) keeps: a copy of the first bytes of another object, or the block
 * itself that the library made. */
FN(b_part) {
    UNUSED;
    if (is_obj(a[0], O_BYTES)) {
        *ret = a[0];
        return true;
    }
    Value block;
    NEED_INT(1);
    if (a[1].t == V_NULL || !is_bytes(a[0]) || !vm_get_field(vm, a[0], atom(vm->at, "b"), &block) ||
        !is_obj(block, O_BYTES))
        return vm_throw(vm, "Null Access");
    const int length = as_int(a[1]);
    if (length < 0)
        return vm_throw(vm, "Invalid length");
    vm_room(vm, (size_t)length + 256);
    BytesO *source = AS(BytesO, block), *copy = bytes_new(vm, length);
    if (length && source->n)
        memcpy(copy->b, source->b, (size_t)(length < source->n ? length : source->n));
    *ret = OBJV(copy);
    return true;
}

/* eval.NativeString has the same storage as a string, but byte indexes and its own
 * identity under Dynamic. Only the conversion back to String counts characters. */
#define NEED_NS(i)                                                                                 \
    do {                                                                                           \
        if (!is_obj(a[i], O_NATIVE_STRING))                                                        \
            return vm_unexpected(vm, a[i], "native string");                                       \
    } while (0)

static Str *ns_raw(VM *vm, size_t length) {
    Str *s = str_raw(vm, length);
    s->h.kind = O_NATIVE_STRING;
    s->cps = s->len;
    return s;
}

FN(ns_copy) {
    UNUSED;
    const void *data;
    size_t length;
    if (is_obj(a[0], O_STR)) {
        data = AS(Str, a[0])->s;
        length = AS(Str, a[0])->len;
    } else {
        NEED_BYTES(0);
        data = BYTES(0)->b;
        length = (size_t)BYTES(0)->n;
    }
    Str *s = ns_raw(vm, length);
    memcpy(s->s, data, length);
    *ret = OBJV(s);
    return true;
}

FN(ns_size) {
    UNUSED;
    NEED_NS(0);
    *ret = INTV((int32_t)AS(Str, a[0])->len);
    return true;
}

FN(ns_code) {
    UNUSED;
    NEED_NS(0);
    NEED_INT(1);
    Str *s = AS(Str, a[0]);
    uint32_t i = (uint32_t)as_int(a[1]);
    if (i >= s->len)
        return vm_throw(vm, "index out of bounds");
    *ret = INTV((unsigned char)s->s[i]);
    return true;
}

FN(ns_slice) {
    UNUSED;
    NEED_NS(0);
    NEED_INT(1);
    if (a[2].t != V_NULL)
        NEED_INT(2);
    Str *s = AS(Str, a[0]);
    int start = as_int(a[1]), length = a[2].t == V_NULL ? (int)s->len : as_int(a[2]);
    if (start < 0 || start > (int)s->len || length < 0)
        return vm_throw(vm, "Invalid arguments for eval.NativeString.sub");
    int left = (int)s->len - start;
    Str *part = ns_raw(vm, (size_t)(length > left ? left : length));
    memcpy(part->s, s->s + start, part->len);
    *ret = OBJV(part);
    return true;
}

FN(ns_concat) {
    UNUSED;
    NEED_NS(0);
    NEED_NS(1);
    Str *x = AS(Str, a[0]), *y = AS(Str, a[1]);
    Str *s = ns_raw(vm, (size_t)x->len + y->len);
    memcpy(s->s, x->s, x->len);
    memcpy(s->s + x->len, y->s, y->len);
    *ret = OBJV(s);
    return true;
}

#undef NEED_NS

/* ---- floating point bits ----
 *
 * The bits of a Float as one Int, or as two for the whole of it, and back. */

FN(f_i32) {
    UNUSED;
    NOT_NULL(ARG(0));
    float f = (float)as_num(a[0]);
    int32_t i;
    memcpy(&i, &f, 4);
    *ret = INTV(i);
    return true;
}

FN(f_of32) {
    UNUSED;
    NOT_NULL(ARG(0));
    int32_t i = as_int(a[0]);
    float f;
    memcpy(&f, &i, 4);
    *ret = FLOATV((double)f);
    return true;
}

FN(f_hi) {
    UNUSED;
    NOT_NULL(ARG(0));
    double d = as_num(a[0]);
    uint64_t u;
    memcpy(&u, &d, 8);
    *ret = INTV((int32_t)(uint32_t)(u >> 32));
    return true;
}

FN(f_lo) {
    UNUSED;
    NOT_NULL(ARG(0));
    double d = as_num(a[0]);
    uint64_t u;
    memcpy(&u, &d, 8);
    *ret = INTV((int32_t)(uint32_t)u);
    return true;
}

FN(f_of64) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1));
    uint64_t u = (uint64_t)(uint32_t)as_int(a[0]) | (uint64_t)(uint32_t)as_int(a[1]) << 32;
    double d;
    memcpy(&d, &u, 8);
    *ret = FLOATV(d);
    return true;
}

/* ---- dates ----
 *
 * A Date is a number of seconds since 1970. The C library breaks it down, for the time zone of the
 * computer or for UTC, and puts it together. */

/* Throws what the reference does for a time that the C library cannot represent. */
static bool calendar_time(VM *vm, double s, bool utc, struct tm *out) {
    /* NaN survives getTime(), but calendar conversion uses the epoch. */
    if (isnan(s))
        s = 0;
    if (!(fabs(s) < 9e18))
        return vm_throw(vm, "Invalid argument(%s, )", utc ? "gmtime" : "localtime");
    int64_t seconds = (int64_t)s; /* truncate fractional seconds even before 1970 */
    time_t t = (time_t)seconds;
    if ((double)t != (double)seconds)
        return vm_throw(vm, "Invalid date");
    struct tm *p = utc ? gmtime(&t) : localtime(&t);
    if (!p || p->tm_year > INT_MAX - 1900)
        return vm_throw(vm, "Invalid date");
    *out = *p; /* the next UTC or local conversion may reuse this storage */
    return true;
}

/* An array: year, month from 0, day of the month from 1, hour, minute, second, day of the week from
 * 0 for Sunday. */
static bool ret_calendar(VM *vm, double s, bool utc, Value *ret) {
    struct tm t;
    if (!calendar_time(vm, s, utc, &t))
        return false;
    Arr *r = arr_new(vm, 7);
    int fields[] = {
        t.tm_year + 1900, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, t.tm_wday,
    };
    for (int i = 0; i < 7; i++)
        arr_push(vm, r, INTV(fields[i]));
    *ret = OBJV(r);
    return true;
}

/* The second argument is true for toString, which fails with another message in the reference. */
FN(d_local) {
    if (n > 1 && a[1].t == V_BOOL && a[1].u.i && fabs(as_num(a[0])) >= 9e18)
        return vm_eval_error(vm, "Unix.Unix_error(Unix.EINVAL, \"localtime\", \"\")");
    return ret_calendar(vm, as_num(a[0]), false, ret);
}

FN(d_utc) {
    UNUSED;
    return ret_calendar(vm, as_num(a[0]), true, ret);
}

/* The minutes from local time to UTC, positive west of Greenwich. */
FN(d_offset) {
    UNUSED;
    struct tm local, utc;
    if (!calendar_time(vm, as_num(a[0]), false, &local) ||
        !calendar_time(vm, as_num(a[0]), true, &utc))
        return false;
    /* Only the offset needs both calendars converted back through mktime.
     * A failure here must not invalidate getHours(), getFullYear(), etc. */
    utc.tm_isdst = local.tm_isdst = -1;
    time_t here = mktime(&local);
    time_t there = mktime(&utc);
    if (here == (time_t)-1 || there == (time_t)-1)
        return vm_throw(vm, "Result too large(mktime, )");
    *ret = INTV((int)(difftime(there, here) / 60));
    return true;
}

/* From year, month, day, hour, minute and second in local time. */
FN(d_make) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1) | ARG(2) | ARG(3) | ARG(4) | ARG(5));
    if (as_int(a[0]) < INT_MIN + 1900)
        return vm_throw(vm, "Result too large(mktime, )");
    struct tm t = {
        .tm_year = as_int(a[0]) - 1900,
        .tm_mon = as_int(a[1]),
        .tm_mday = as_int(a[2]),
        .tm_hour = as_int(a[3]),
        .tm_min = as_int(a[4]),
        .tm_sec = as_int(a[5]),
        .tm_isdst = -1, /* the C library finds out about daylight saving time */
    };
    time_t seconds = mktime(&t);
    if (seconds == (time_t)-1)
        return vm_throw(vm, "Result too large(mktime, )");
    *ret = FLOATV((double)seconds);
    return true;
}

/* ---- positions of EReg ----
 *
 * The library part of EReg works with byte offsets and turns them into characters at the end. Its
 * calls are typed, only the string may be null. */

FN(re_byte_length) {
    UNUSED;
    if (!is_obj(a[0], O_STR))
        return vm_throw(vm, "Null Access");
    *ret = INTV((int32_t)AS(Str, a[0])->len);
    return true;
}

FN(re_boundary) {
    UNUSED;
    if (!is_obj(a[0], O_STR))
        return vm_throw(vm, "Null Access");
    Str *s = AS(Str, a[0]);
    uint32_t at = (uint32_t)a[1].u.i; /* a negative one is beyond the end this way */
    *ret = BOOLV(at == s->len || (at < s->len && ((unsigned char)s->s[at] & 0xc0) != 0x80));
    return true;
}

FN(re_char_pos) {
    UNUSED;
    if (!is_obj(a[0], O_STR))
        return vm_throw(vm, "Null Access");
    Str *s = AS(Str, a[0]);
    int offset = a[1].u.i;
    if (offset < 0 || (uint32_t)offset > s->len)
        return vm_throw(vm, "Invalid position");
    int chars = offset;
    if (s->cps != s->len) {
        for (int i = 0; i < offset; i++)
            chars -= ((unsigned char)s->s[i] & 0xc0) == 0x80;
    }
    *ret = INTV(chars);
    return true;
}

FN(re_byte_slice) {
    UNUSED;
    if (!is_obj(a[0], O_STR))
        return vm_throw(vm, "Null Access");
    Str *s = AS(Str, a[0]);
    int start = a[1].u.i, stop = a[2].u.i;
    if (start < 0 || stop < start || (uint32_t)stop > s->len)
        return vm_throw(vm, "Invalid range");
    if (!start && (uint32_t)stop == s->len) {
        *ret = a[0];
        return true;
    }
    vm_room(vm, (size_t)(stop - start) + 256);
    Str *part = str_new(vm, s->s + start, (size_t)(stop - start));
    /* the rest of a character that was cut counts as one */
    if (part->len && ((unsigned char)part->s[0] & 0xc0) == 0x80)
        part->cps++;
    *ret = OBJV(part);
    return true;
}

FN(re_bad_offset) {
    UNUSED;
    return vm_eval_error(vm, "Pcre2.Error(2)");
}

/* ---- metadata ---- */

FN(meta_of) {
    UNUSED;
    if (is_obj(a[0], O_CLASS) && AS(Class, a[0])->meta)
        *ret = OBJV(AS(Class, a[0])->meta);
    return true;
}

/* ---- the table ---- */

Native io_native(const char *name) {
    static const struct {
        const char *name;
        Native fn;
    } table[] = {
        {"haxe.Resource.listNames", res_names},
        {"haxe.Resource.raw", res_raw},
        {"haxe.macro.Context.flags", build_flags},
        {"eval._NativeString.NativeStringData.copy", ns_copy},
        {"eval._NativeString.NativeStringData.size", ns_size},
        {"eval._NativeString.NativeStringData.code", ns_code},
        {"eval._NativeString.NativeStringData.slice", ns_slice},
        {"eval._NativeString.NativeStringData.bytes", b_of},
        {"eval._NativeString.NativeStringData.concat", ns_concat},
        {"haxe.io.RawBytes.alloc", b_alloc},
        {"haxe.io.RawBytes.size", b_len},
        {"haxe.io.RawBytes.get", b_get},
        {"haxe.io.RawBytes.set", b_set},
        {"haxe.io.RawBytes.read", b_read},
        {"haxe.io.RawBytes.write", b_write},
        {"haxe.io.RawBytes.asInt", b_as_int},
        {"haxe.io.RawBytes.asIndex", b_as_index},
        {"haxe.io.RawBytes.asNumber", b_as_number},
        {"haxe.io.RawBytes.checkInstance", b_instance},
        {"haxe.io.RawBytes.checkBytes", b_check_bytes},
        {"haxe.io.RawBytes.part", b_part},
        {"haxe.io.RawBytes.blit", b_blit},
        {"haxe.io.RawBytes.fill", b_fill},
        {"haxe.io.RawBytes.compare", b_cmp},
        {"haxe.io.RawBytes.string", b_str},
        {"haxe.io.RawBytes.valid", b_valid},
        {"haxe.io.RawBytes.ofString", b_of},
        {"haxe.io.RawBytes.print", b_put},
        {"haxe.io.FPHelper.floatToI32", f_i32},
        {"haxe.io.FPHelper.i32ToFloat", f_of32},
        {"haxe.io.FPHelper.high", f_hi},
        {"haxe.io.FPHelper.low", f_lo},
        {"haxe.io.FPHelper.i64ToDouble", f_of64},
        {"Date.local", d_local},
        {"Date.utc", d_utc},
        {"Date.make", d_make},
        {"Date.offset", d_offset},
        {"haxe.rtti.NativeMeta.of", meta_of},
        {"haxe.rtti._Meta.NativeMeta.of", meta_of},
        {"EReg.byteLength", re_byte_length},
        {"EReg.byteSlice", re_byte_slice},
        {"EReg.charPos", re_char_pos},
        {"EReg.isBoundary", re_boundary},
        {"EReg.compile", re_new},
        {"EReg.badOffset", re_bad_offset},
        {"EReg.checkReplacement", re_template},
        {"EReg.isGlobal", re_global},
        {"EReg.exec", re_exec},
    };
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        if (!strcmp(table[i].name, name))
            return table[i].fn;
    }
    Native f = thread_native(name);
    return f ? f : file_native(name);
}
