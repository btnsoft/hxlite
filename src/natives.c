/* Built-in functions behind the body-less declarations of the standard library: output and the
 * system, Std, Math, String, Array, StringBuf, Map, Reflect and Type. The table at the end connects
 * them with their Haxe names; natives_io.c and the files it names have the rest.
 *
 * What every native, FN(name), can rely on and has to keep:
 *   a      the arguments. They lie on the stack of the VM, so the collector sees them, and there
 *          are at least as many as the declaration has parameters: those left out are null
 *   *ret   is null already; a native without a result just returns true
 *   false  means that an exception has been thrown, or that the program ends
 * The types of the arguments are not certain. Values that came through Dynamic are checked here.
 *
 * Allocating never collects. What may collect is vm_room and everything that can run code of the
 * program or the host: vm_run, vm_new, to_str, thread_wait, the output. An object that is only in a
 * C variable needs a ROOT across those.
 *
 * Prefixes: m_ Math, s_ String, st_ StringTools, a_ Array, b_ StringBuf, h_ the maps, r_ Reflect,
 * t_ Type. ret_ stands for a helper that stores a result. */
#include "vm.h"
#include "unicode.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define FN(name) static bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret
#define ARG(i) (1 << (i)) /* for NOT_NULL */
#define STR(i) AS(Str, a[i])
#define NEED_STR(i)                                                                                \
    do {                                                                                           \
        if (!is_obj(a[i], O_STR))                                                                  \
            return vm_unexpected(vm, a[i], "string");                                              \
    } while (0)
#define NEED_ARR(i)                                                                                \
    do {                                                                                           \
        if (!is_obj(a[i], O_ARR))                                                                  \
            return vm_unexpected(vm, a[i], "array");                                               \
    } while (0)
/* A null passes. Where it has no meaning NOT_NULL stands before this. */
#define NUMBER(i, want)                                                                            \
    do {                                                                                           \
        if (a[i].t != V_INT && a[i].t != V_FLOAT && a[i].t != V_NULL)                              \
            return vm_unexpected(vm, a[i], want);                                                  \
    } while (0)
#define NEED_INT(i) NUMBER(i, "int")
#define NEED_NUM(i) NUMBER(i, "number")

/* Both give 0 for what is not a number. */
static double as_num(Value v) {
    return v.t == V_INT ? v.u.i : v.t == V_FLOAT ? v.u.f : 0.0;
}

static int as_int(Value v) {
    return v.t == V_INT ? v.u.i : v.t == V_FLOAT ? hx_f2i(v.u.f) : 0;
}

static bool ret_str(VM *vm, Value *ret, const char *s, size_t n) {
    *ret = OBJV(str_new(vm, s, n));
    return true;
}

/* ---- output ---- */

/* fd: 1 the standard output, 2 the error stream. May stay in a buffer. */
static void write_output(VM *vm, const char *s, size_t n, int fd) {
    if (vm->out)
        vm->out(vm->out_ud, s, n, fd);
    else if (fd == 2)
        fwrite(s, 1, n, stderr);
    else
        os_say(vm, s, n);
}

void vm_put(VM *vm, const char *s, size_t n, int fd) {
    write_output(vm, s, n, fd);
    if (vm->out)
        return;
    if (fd == 2)
        fflush(stderr);
    else
        os_say_flush(vm);
}

/* The host function that receives the text may call back and collect, hence the roots. */
FN(sys_print) {
    UNUSED;
    Str *s;
    if (!to_str(vm, a[0], &s))
        return false;
    ROOT(vm, OBJV(s));
    vm_put(vm, s->s, s->len, 1);
    vm->ntemps--;
    return true;
}

FN(sys_println) {
    UNUSED;
    Str *s;
    if (!to_str(vm, a[0], &s))
        return false;
    ROOT(vm, OBJV(s));
    write_output(vm, s->s, s->len, 1);
    vm->ntemps--;
    vm_put(vm, "\n", 1, 1);
    return true;
}

FN(sys_args) {
    UNUSED;
    Arr *r = arr_new(vm, vm->nargs);
    for (int i = 0; i < vm->nargs; i++)
        arr_push(vm, r, OBJV(str_new(vm, vm->args[i], strlen(vm->args[i]))));
    *ret = OBJV(r);
    return true;
}

FN(sys_env) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_ENV_READ, "Sys.getEnv");
    NEED_STR(0);
    return os_get_env(vm, a[0], ret);
}

FN(sys_time) {
    UNUSED;
    *ret = FLOATV(vm_now());
    return true;
}

FN(sys_cpu) {
    UNUSED;
    *ret = FLOATV((double)clock() / CLOCKS_PER_SEC);
    return true;
}

FN(sys_sleep) {
    UNUSED;
    return thread_wait(vm, vm_now() + as_num(a[0]), true);
}

/* Unwinds like an exception that no handler sees, see vm->exiting. */
FN(sys_exit) {
    UNUSED;
    vm->exit_code = as_int(a[0]);
    vm->exiting = true;
    vm->exc = NULLV;
    return false;
}

FN(sys_name) {
    UNUSED;
#if defined(__APPLE__)
    return ret_str(vm, ret, "Mac", 3);
#elif defined(_WIN32)
    return ret_str(vm, ret, "Windows", 7);
#else
    return ret_str(vm, ret, "Linux", 5);
#endif
}

/* ---- Std ---- */

FN(std_string) {
    UNUSED;
    Str *s;
    if (!to_str(vm, a[0], &s))
        return false;
    *ret = OBJV(s);
    return true;
}

FN(std_is) {
    UNUSED;
    *ret = BOOLV(is_obj(a[1], O_CLASS) && val_is(vm, a[0], AS(Class, a[1])));
    return true;
}

FN(std_int) {
    UNUSED;
    *ret = a[0].t == V_INT ? a[0] : a[0].t == V_FLOAT ? INTV(hx_f2i(a[0].u.f)) : NULLV;
    return true;
}

static bool is_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* The value of a digit up to base 16, -1 for any other character. */
static int hex_digit(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Gives null for everything that is not a number. */
FN(std_parse_int) {
    UNUSED;
    if (!is_obj(a[0], O_STR))
        return true;
    const char *s = STR(0)->s, *end = s + STR(0)->len;
    while (s < end && is_space(*s))
        s++;
    bool negative = false;
    if (s < end && (*s == '-' || *s == '+'))
        negative = *s++ == '-';
    const bool hex = end - s >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    if (hex)
        s += 2;

    /* the number ends where its digits do, what follows does not matter */
    const int base = hex ? 16 : 10;
    uint64_t value = 0;
    int digits = 0;
    for (; s < end; s++, digits++) {
        int digit = hex_digit(*s);
        if (digit < 0 || digit >= base)
            break;
        value = value * (unsigned)base + (unsigned)digit;
        if (value > 0xFFFFFFFFu)
            return true;
    }
    /* hexadecimal digits spell the 32 bits, a decimal number has to be in the range of Int */
    if (!digits || (!hex && value > (negative ? 2147483648u : 2147483647u)))
        return true;
    uint32_t bits = (uint32_t)value;
    *ret = INTV((int32_t)(negative ? 0u - bits : bits));
    return true;
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* Gives NaN for everything that is not a number. */
FN(std_parse_float) {
    UNUSED;
    *ret = FLOATV(named_nan());
    if (!is_obj(a[0], O_STR))
        return true;
    const char *s = STR(0)->s, *end = s + STR(0)->len;
    while (s < end && is_space(*s))
        s++;
    bool negative = false;
    if (s < end && (*s == '-' || *s == '+'))
        negative = *s++ == '-';

    /* Everything that could belong to a number has to be one number: "1-2" is none, "1px" is 1. */
    const char *candidate_end = s;
    while (candidate_end < end &&
           (is_digit(*candidate_end) || (*candidate_end && strchr("+-eE.", *candidate_end))))
        candidate_end++;

    const char *p = s;
    int digits = 0;
    for (; p < end && is_digit(*p); p++)
        digits++;
    if (p < end && *p == '.') {
        p++;
        for (; p < end && is_digit(*p); p++)
            digits++;
    }
    if (!digits)
        return true;
    if (p < end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < end && (*p == '-' || *p == '+'))
            p++;
        if (p == end || !is_digit(*p))
            return true;
        while (p < end && is_digit(*p))
            p++;
    }
    if (p != candidate_end)
        return true;

    size_t used;
    double value = hx_strtod(&vm->mem, s, (size_t)(p - s), &used);
    *ret = FLOATV(negative ? -value : value);
    return true;
}

/* The xorshift128 generator. A state of zeros is one that has not been seeded yet. */
static uint32_t next_random(VM *vm) {
    if (!(vm->rng[0] | vm->rng[1] | vm->rng[2] | vm->rng[3])) {
        uint32_t s = (uint32_t)time(NULL) ^ (uint32_t)clock() ^ (uint32_t)(uintptr_t)vm;
        for (int i = 0; i < 4; i++) {
            s = s * 1664525u + 1013904223u;
            vm->rng[i] = s | 1u;
        }
    }
    uint32_t *r = vm->rng, t = r[3], s = r[0];
    r[3] = r[2];
    r[2] = r[1];
    r[1] = s;
    t ^= t << 11;
    t ^= t >> 8;
    return r[0] = t ^ s ^ (s >> 19);
}

/* A number below the limit. The generator has 2^32 results: those behind the last full round of the
 * limit are drawn again, or small numbers would come up more often. */
static uint32_t random_below(VM *vm, uint32_t limit) {
    uint32_t drawn, number;
    do {
        drawn = next_random(vm);
        number = drawn % limit;
    } while (drawn - number > 0u - limit);
    return number;
}

FN(std_random) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_INT(0);
    int limit = as_int(a[0]);
    *ret = INTV(limit <= 1 ? 0 : (int32_t)random_below(vm, (uint32_t)limit));
    return true;
}

/* ---- Math ---- */

/* A function of one number x that gives a Float. */
#define MATH1(name, expr)                                                                          \
    FN(name) {                                                                                     \
        UNUSED;                                                                                    \
        NOT_NULL(ARG(0));                                                                          \
        NEED_NUM(0);                                                                               \
        double x = as_num(a[0]);                                                                   \
        *ret = FLOATV(expr);                                                                       \
        return true;                                                                               \
    }
MATH1(m_sin, sin(x))
MATH1(m_cos, cos(x))
MATH1(m_tan, tan(x))
MATH1(m_asin, asin(x))
MATH1(m_acos, acos(x))
MATH1(m_atan, atan(x))
MATH1(m_exp, exp(x))
MATH1(m_log, log(x))
MATH1(m_sqrt, x < 0 ? named_nan() : sqrt(x))
MATH1(m_ffloor, floor(x))
MATH1(m_fceil, ceil(x))
MATH1(m_fround, floor(x + 0.5))

FN(m_abs) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_NUM(0);
    if (a[0].t == V_INT) {
        /* unsigned, because the smallest Int has no positive counterpart and stays as it is */
        int32_t i = a[0].u.i;
        *ret = INTV(i < 0 ? (int32_t)(0u - (uint32_t)i) : i);
    } else {
        *ret = FLOATV(fabs(as_num(a[0])));
    }
    return true;
}

FN(m_min) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1));
    NEED_NUM(0);
    NEED_NUM(1);
    double x = as_num(a[0]), y = as_num(a[1]);
    *ret = FLOATV(isnan(x) || isnan(y) ? named_nan() : x < y ? x : y);
    return true;
}

FN(m_max) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1));
    NEED_NUM(0);
    NEED_NUM(1);
    double x = as_num(a[0]), y = as_num(a[1]);
    *ret = FLOATV(isnan(x) || isnan(y) ? named_nan() : x < y ? y : x);
    return true;
}

FN(m_atan2) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1));
    NEED_NUM(0);
    NEED_NUM(1);
    *ret = FLOATV(atan2(as_num(a[0]), as_num(a[1])));
    return true;
}

FN(m_pow) {
    UNUSED;
    NOT_NULL(ARG(0) | ARG(1));
    NEED_NUM(0);
    NEED_NUM(1);
    *ret = FLOATV(pow(as_num(a[0]), as_num(a[1])));
    return true;
}

FN(m_round) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_NUM(0);
    *ret = a[0].t == V_INT ? a[0] : INTV(hx_round_i(floor(as_num(a[0]) + 0.5)));
    return true;
}

FN(m_floor) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_NUM(0);
    *ret = a[0].t == V_INT ? a[0] : INTV(hx_round_i(floor(as_num(a[0]))));
    return true;
}

FN(m_ceil) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_NUM(0);
    *ret = a[0].t == V_INT ? a[0] : INTV(hx_round_i(ceil(as_num(a[0]))));
    return true;
}

/* All 53 bits that a Float between 0 and 1 can have. */
FN(m_random) {
    UNUSED;
    const uint32_t high = next_random(vm) >> 5, low = next_random(vm) >> 6;
    *ret = FLOATV(((double)high * 67108864.0 + (double)low) / 9007199254740992.0);
    return true;
}

FN(m_finite) {
    UNUSED;
    *ret = BOOLV(a[0].t != V_FLOAT || (isfinite(a[0].u.f)));
    return true;
}

FN(m_nan) {
    UNUSED;
    *ret = BOOLV(a[0].t == V_FLOAT ? isnan(a[0].u.f) : a[0].t != V_INT);
    return true;
}

/* ---- String ----
 *
 * Positions in the language count characters, Str.s holds UTF-8. A string of len bytes and cps
 * characters uses byte indexes when both are equal. This also covers raw slices from Bytes. */

/* Eval's character constructor accepts the full nonnegative Int range.
 * Its long sequences are local to runtime strings. Source, input bytes
 * and the host API continue to use the strict UTF-8 decoder. */
static int eval_encode(uint32_t cp, char out[6]) {
    if (cp < 0x200000)
        return utf8_encode(cp, out);
    int len = cp < 0x4000000 ? 5 : 6;
    for (int i = len - 1; i > 0; i--, cp >>= 6)
        out[i] = (char)(0x80 | (cp & 63));
    out[0] = (char)((len == 5 ? 0xf8 : 0xfc) | cp);
    return len;
}

/* Reads what eval_encode writes, anything else like utf8_decode. */
static int eval_decode(const char *s, size_t n, uint32_t *cp) {
    if (!n || (unsigned char)s[0] < 0xf4)
        return utf8_decode(s, n, cp);
    unsigned char start = (unsigned char)s[0];
    int len = start < 0xf8 ? 4 : start < 0xfc ? 5 : 6;
    if (start >= 0xfe || n < (size_t)len)
        return utf8_decode(s, n, cp);
    uint32_t v = start & (0x7fu >> len);
    for (int i = 1; i < len; i++) {
        if (((unsigned char)s[i] & 0xc0) != 0x80)
            return utf8_decode(s, n, cp);
        v = (v << 6) | (s[i] & 63);
    }
    if (v < (len == 4 ? 0x10000u : len == 5 ? 0x200000u : 0x4000000u))
        return utf8_decode(s, n, cp);
    *cp = v;
    return len;
}

/* Where character i starts, clamped to both ends of the string.
 *
 * The VM remembers the last place it has found in a string that is not ASCII. A loop over the
 * characters goes on from there, in either direction, and does not start over every time. */
static uint32_t byte_offset(VM *vm, Str *s, int i) {
    if (i <= 0)
        return 0;
    if (s->len == s->cps)
        return (uint32_t)i > s->len ? s->len : (uint32_t)i;
    if ((uint32_t)i >= s->cps)
        return s->len;
    uint32_t byte = 0, at = 0, want = (uint32_t)i;
    if (vm->str_at == s && (want >= vm->at_char || vm->at_char - want < want)) {
        at = vm->at_char;
        byte = vm->at_byte;
    }
    /* Concatenated partial byte slices can have more logical positions than lead bytes. */
    for (; at < want && byte < s->len; at++) {
        byte++;
        while (byte < s->len && ((unsigned char)s->s[byte] & 0xC0u) == 0x80u)
            byte++;
    }
    for (; at > want && byte > 0; at--) {
        byte--;
        while (byte > 0 && ((unsigned char)s->s[byte] & 0xC0u) == 0x80u)
            byte--;
    }
    if (at != want)
        return byte;
    vm->str_at = s;
    vm->at_char = at;
    vm->at_byte = byte;
    return byte;
}

/* The other way round: how many characters start in the first bytes of s. */
static int char_index(Str *s, uint32_t bytes) {
    if (s->len == s->cps)
        return (int)bytes;
    int count = 0;
    for (uint32_t i = 0; i < bytes; i++)
        count += ((unsigned char)s->s[i] & 0xc0) != 0x80;
    return count;
}

/* The characters from..to-1. The whole string is not copied. */
static bool ret_slice(VM *vm, Str *s, int from, int to, Value *ret) {
    uint32_t start = byte_offset(vm, s, from);
    uint32_t end = to >= (int)s->cps ? s->len : byte_offset(vm, s, to);
    if (end < start)
        end = start;
    if (start == 0 && end == s->len) {
        *ret = OBJV(s);
        return true;
    }
    return ret_str(vm, ret, s->s + start, end - start);
}

FN(s_new) {
    UNUSED;
    NEED_STR(1);
    *ret = a[1];
    return true;
}

FN(s_self) {
    UNUSED;
    NEED_STR(0);
    *ret = a[0];
    return true;
}

static bool ret_recased(VM *vm, Str *s, bool up, Value *ret) {
    Buf b;
    buf_init(&b, &vm->mem);
    for (uint32_t i = 0; i < s->len;) {
        uint32_t cp;
        int size = eval_decode(s->s + i, s->len - i, &cp);
        if (cp > 0x10ffff) /* no letter, see eval_encode */
            buf_put(&b, s->s + i, (size_t)size);
        else
            buf_utf8(&b, up ? uni_upper(cp) : uni_lower(cp));
        i += (uint32_t)size;
    }
    ret_str(vm, ret, b.n ? b.s : "", b.n);
    buf_free(&b);
    return true;
}

FN(s_upper) {
    UNUSED;
    NEED_STR(0);
    return ret_recased(vm, STR(0), true, ret);
}

FN(s_lower) {
    UNUSED;
    NEED_STR(0);
    return ret_recased(vm, STR(0), false, ret);
}

FN(s_char_at) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_STR(0);
    NEED_INT(1);
    int i = as_int(a[1]);
    if (i < 0 || i >= (int)STR(0)->cps)
        return ret_str(vm, ret, "", 0);
    return ret_slice(vm, STR(0), i, i + 1, ret);
}

FN(s_code_at) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_STR(0);
    NEED_INT(1);
    int i = as_int(a[1]);
    Str *s = STR(0);
    if (i < 0 || i >= (int)s->cps)
        return true;
    uint32_t cp, at = byte_offset(vm, s, i);
    eval_decode(s->s + at, s->len - at, &cp);
    *ret = INTV((int32_t)cp);
    return true;
}

/* The first t in s at or after a byte offset, itself as a byte offset, or -1. */
static int find_text(Str *s, Str *t, uint32_t from) {
    if (t->len > s->len)
        return -1;
    for (uint32_t i = from; i + t->len <= s->len; i++) {
        const char *p = t->len ? memchr(s->s + i, t->s[0], s->len - t->len - i + 1) : s->s + i;
        if (!p)
            return -1;
        i = (uint32_t)(p - s->s);
        if (!memcmp(p, t->s, t->len))
            return (int)i;
    }
    return -1;
}

/* Where an empty text is found: at the start of the search, moved into the string. */
static int clamp_index(const Str *s, int at) {
    if (at > (int)s->cps)
        return (int)s->cps;
    return at < 0 ? 0 : at;
}

FN(s_index) {
    UNUSED;
    NEED_STR(0);
    NEED_STR(1);
    NEED_INT(2);
    Str *s = STR(0), *text = STR(1);
    int start = a[2].t == V_NULL ? 0 : as_int(a[2]);
    if (!text->len) {
        *ret = INTV(clamp_index(s, start));
        return true;
    }
    if (start < 0) { /* counted from the end */
        start += (int)s->cps;
        if (start < 0)
            start = 0;
    }
    int found = find_text(s, text, byte_offset(vm, s, start));
    *ret = INTV(found < 0 ? -1 : char_index(s, (uint32_t)found));
    return true;
}

FN(s_last) {
    UNUSED;
    NEED_STR(0);
    NEED_STR(1);
    NEED_INT(2);
    Str *s = STR(0), *text = STR(1);
    int start = a[2].t == V_NULL ? (int)s->cps : as_int(a[2]);
    if (!text->len) {
        *ret = INTV(clamp_index(s, start));
        return true;
    }
    *ret = INTV(-1);
    if (start < 0 || text->len > s->len)
        return true;
    uint32_t at = byte_offset(vm, s, start);
    if (at > s->len - text->len)
        at = s->len - text->len;
    for (;; at--) {
        if (!memcmp(s->s + at, text->s, text->len)) {
            *ret = INTV(char_index(s, at));
            return true;
        }
        if (!at)
            return true;
    }
}

FN(s_split) {
    UNUSED;
    NEED_STR(0);
    NEED_STR(1);
    Str *s = STR(0), *separator = STR(1);
    Arr *parts = arr_new(vm, 4);
    *ret = OBJV(parts);
    if (!separator->len) { /* every character on its own */
        for (uint32_t i = 0; i < s->len;) {
            uint32_t cp;
            int size = eval_decode(s->s + i, s->len - i, &cp);
            arr_push(vm, parts, OBJV(str_new(vm, s->s + i, (size_t)size)));
            i += (uint32_t)size;
        }
        return true;
    }
    uint32_t from = 0;
    for (;;) {
        int found = find_text(s, separator, from);
        if (found < 0)
            break;
        arr_push(vm, parts, OBJV(str_new(vm, s->s + from, (uint32_t)found - from)));
        from = (uint32_t)found + separator->len;
    }
    arr_push(vm, parts, OBJV(str_new(vm, s->s + from, s->len - from)));
    return true;
}

FN(s_substr) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_STR(0);
    NEED_INT(1);
    NEED_INT(2);
    Str *s = STR(0);
    int len = (int)s->cps, start = as_int(a[1]);
    if (start < len && a[2].t == V_FLOAT)
        return vm_unexpected(vm, a[2], "int");
    if (start < 0) { /* counted from the end */
        start += len;
        if (start < 0)
            start = 0;
    }
    if (start > len)
        start = len;
    /* a negative count leaves out as many characters at the end */
    int64_t count = a[2].t == V_NULL ? len - start : as_int(a[2]);
    int64_t end = count < 0 ? len + count : start + count;
    if (end > len)
        end = len;
    if (end < start)
        end = start;
    return ret_slice(vm, s, start, (int)end, ret);
}

FN(s_substring) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_STR(0);
    NEED_INT(1);
    NEED_INT(2);
    Str *s = STR(0);
    const int len = (int)s->cps;
    int start = as_int(a[1]), end = a[2].t == V_NULL ? len : as_int(a[2]);
    if (start < 0)
        start = 0;
    if (end < 0)
        end = 0;
    if (start > end) {
        int swap = start;
        start = end;
        end = swap;
    }
    if (start > len)
        start = len;
    if (end > len)
        end = len;
    return ret_slice(vm, s, start, end, ret);
}

FN(s_from_code) {
    UNUSED;
    NOT_NULL(ARG(0));
    NEED_INT(0);
    char b[6];
    int c = as_int(a[0]);
    if (c < 0)
        return vm_eval_error(vm, "Invalid_argument(\"UChar.uint_chr\")");
    return ret_str(vm, ret, b, (size_t)eval_encode((uint32_t)c, b));
}

FN(st_url_enc) {
    UNUSED;
    NEED_STR(0);
    Buf b;
    buf_init(&b, &vm->mem);
    for (uint32_t i = 0; i < STR(0)->len; i++) {
        unsigned char c = (unsigned char)STR(0)->s[i];
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            c == '-' || c == '_' || c == '.')
            buf_putc(&b, (char)c);
        else
            buf_printf(&b, "%%%02X", c);
    }
    ret_str(vm, ret, b.n ? b.s : "", b.n);
    buf_free(&b);
    return true;
}

/* The byte spelled "%41" at offset i, -1 when there is no such thing. */
static int percent_byte(Str *s, uint32_t i) {
    if (i + 2 >= s->len || s->s[i] != '%')
        return -1;
    int high = hex_digit(s->s[i + 1]), low = hex_digit(s->s[i + 2]);
    return high < 0 || low < 0 ? -1 : high * 16 + low;
}

/* Reads the character whose first byte is spelled at *at, and moves *at to the last letter it has
 * read. The first byte says how many follow. False when one of those is missing; their upper bits
 * are not checked. */
static bool read_percent_char(Str *s, uint32_t *at, int first, uint32_t *cp) {
    int more;
    if (first < 0x80) {
        more = 0;
        *cp = (uint32_t)first;
    } else if (first < 0xE0) {
        more = 1;
        *cp = (uint32_t)(first & 0x3F);
    } else if (first < 0xF0) {
        more = 2;
        *cp = (uint32_t)(first & 0x1F);
    } else {
        more = 3;
        *cp = (uint32_t)(first & 0x0F);
    }
    *at += 2;
    for (; more > 0; more--, *at += 3) {
        int next = percent_byte(s, *at + 1);
        if (next < 0)
            return false;
        *cp = *cp << 6 | (uint32_t)(next & 0x7F);
    }
    return true;
}

FN(st_url_dec) {
    UNUSED;
    NEED_STR(0);
    Buf b;
    Str *s = STR(0);
    buf_init(&b, &vm->mem);
    for (uint32_t i = 0; i < s->len; i++) {
        if (s->s[i] == '+') {
            buf_putc(&b, ' ');
            continue;
        }
        if (s->s[i] != '%') {
            buf_putc(&b, s->s[i]);
            continue;
        }
        int first = percent_byte(s, i);
        if (first < 0)
            continue; /* a lone percent sign disappears */
        uint32_t cp;
        if (!read_percent_char(s, &i, first, &cp)) {
            buf_free(&b);
            return vm_throw(vm, "Malformed");
        }
        char utf8[4];
        buf_put(&b, utf8, (size_t)utf8_encode(cp, utf8));
    }
    ret_str(vm, ret, b.n ? b.s : "", b.n);
    buf_free(&b);
    return true;
}

/* ---- Array ----
 *
 * vm_room stands before the larger allocations: it collects when they would not fit the budget. */

#define ARR(i) AS(Arr, a[i])

static void copy_range(Value *to, const Arr *from, int start, int n) {
    if (arr_tag(from)) {
        for (int i = 0; i < n; i++)
            to[i] = arr_get(from, (size_t)(start + i));
    } else
        memcpy(to, from->v + start, sizeof(Value) * (size_t)n);
}

FN(a_concat) {
    UNUSED;
    NEED_ARR(0);
    NEED_ARR(1);
    if (ARR(0)->n > INT32_MAX - ARR(1)->n)
        mem_oom(&vm->mem);
    vm_room(vm, ((size_t)ARR(0)->n + (size_t)ARR(1)->n) * sizeof(Value) + 256);
    Arr *first = ARR(0), *second = ARR(1), *all = arr_new(vm, first->n + second->n);
    if (first->n)
        copy_range(all->v, first, 0, first->n);
    if (second->n)
        copy_range(all->v + first->n, second, 0, second->n);
    all->n = first->n + second->n;
    *ret = OBJV(all);
    return true;
}

FN(a_join) {
    UNUSED;
    NEED_ARR(0);
    NEED_STR(1);
    Str *sep = STR(1);
    ROOT(vm, OBJV(sep));
    Buf b;
    buf_init(&b, &vm->mem);
    bool ok = true;
    /* a toString of the program may change the array: its length is read again every time */
    for (int i = 0; i < ARR(0)->n && ok; i++) {
        if (i)
            buf_put(&b, sep->s, sep->len);
        Str *s;
        ok = to_str(vm, arr_get(ARR(0), (size_t)i), &s);
        if (ok)
            buf_put(&b, s->s, s->len);
    }
    vm->ntemps--;
    if (ok)
        ret_str(vm, ret, b.n ? b.s : "", b.n);
    buf_free(&b);
    return ok;
}

FN(a_pop) {
    UNUSED;
    NEED_ARR(0);
    if (ARR(0)->n)
        *ret = arr_get(ARR(0), (size_t)--ARR(0)->n);
    return true;
}

/* Only try once at a growth boundary. The old allocation now has room for
 * several more pushes. Macro decoders use arrays of full Values directly. */
static void try_pack(Arr *r, Value v) {
    if (r->h.flag || (v.t != V_INT && v.t != V_BOOL))
        return;
    for (int i = 0; i < r->n; i++)
        if (r->v[i].t != v.t)
            return;
    r->h.flag = (uint8_t)v.t;
    for (int i = 0; i < r->n; i++)
        arr_store(r, (size_t)i, r->v[i]);
    r->cap *= (int)(sizeof(Value) / sizeof(int32_t));
}

bool native_array_push(VM *vm, Value *a, int n, Value *ret) {
    UNUSED;
    NEED_ARR(0);
    Arr *r = ARR(0);
    if (r->n == 256 && r->cap == r->n && !vm->mac)
        try_pack(r, a[1]);
    if (arr_tag(r) && a[1].t != (uint64_t)arr_tag(r))
        arr_unpack(vm, r);
    if (r->n == r->cap) {
        size_t width = arr_tag(r) ? sizeof(int32_t) : sizeof(Value);
        size_t need = mem_mul(&vm->mem, (size_t)r->n, 2 * width);
        vm_room(vm, need < SIZE_MAX - 64 ? need + 64 : need);
    }
    arr_push(vm, ARR(0), a[1]);
    *ret = INTV(ARR(0)->n);
    return true;
}

static void reverse(Arr *r) {
    for (int i = 0, j = r->n - 1; i < j; i++, j--) {
        Value swap = arr_get(r, (size_t)i);
        arr_store(r, (size_t)i, arr_get(r, (size_t)j));
        arr_store(r, (size_t)j, swap);
    }
}

FN(a_reverse) {
    UNUSED;
    NEED_ARR(0);
    reverse(ARR(0));
    return true;
}

/* Close a gap without widening a packed array. */
static void erase_range(Arr *r, int at, int count) {
    size_t width = arr_tag(r) ? sizeof(int32_t) : sizeof(Value);
    unsigned char *p = (unsigned char *)r->v + (size_t)at * width;
    r->n -= count;
    memmove(p, p + (size_t)count * width, (size_t)(r->n - at) * width);
}

FN(a_shift) {
    UNUSED;
    NEED_ARR(0);
    Arr *r = ARR(0);
    if (!r->n)
        return true;
    *ret = arr_get(r, 0);
    erase_range(r, 0, 1);
    return true;
}

/* Moves both ends into the array and the second one behind the first. A negative start counts from
 * the end of the array. */
static void clamp_range(Arr *r, int *start, int64_t *end) {
    if (*start < 0) {
        *start += r->n;
        if (*start < 0)
            *start = 0;
    }
    if (*start > r->n)
        *start = r->n;
    if (*end > r->n)
        *end = r->n;
    if (*end < *start)
        *end = *start;
}

FN(a_slice) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_ARR(0);
    NEED_INT(1);
    NEED_INT(2);
    Arr *source = ARR(0);
    int start = as_int(a[1]);
    int64_t end = a[2].t == V_NULL ? source->n : as_int(a[2]);
    if (end < 0)
        end += source->n;
    clamp_range(source, &start, &end);
    int count = (int)end - start;
    Arr *part = arr_new(vm, count);
    if (count)
        copy_range(part->v, source, start, count);
    part->n = count;
    *ret = OBJV(part);
    return true;
}

FN(a_splice) {
    UNUSED;
    NOT_NULL(ARG(1) | ARG(2));
    NEED_ARR(0);
    NEED_INT(1);
    NEED_INT(2);
    Arr *source = ARR(0);
    int start = as_int(a[1]);
    int64_t wanted = as_int(a[2]);
    if (wanted < 0) {
        *ret = OBJV(arr_new(vm, 0));
        return true;
    }
    if (start < 0) { /* the end depends on it, so clamp_range would be too late */
        start += source->n;
        if (start < 0)
            start = 0;
    }
    int64_t end = start + wanted;
    clamp_range(source, &start, &end);
    int count = (int)end - start;
    Arr *removed = arr_new(vm, count);
    if (count) {
        copy_range(removed->v, source, start, count);
        erase_range(source, start, count);
    }
    removed->n = count;
    *ret = OBJV(removed);
    return true;
}

static void insert_at(VM *vm, Arr *r, int at, Value v) {
    arr_unpack(vm, r);
    arr_reserve(vm, r, r->n + 1);
    memmove(r->v + at + 1, r->v + at, sizeof(Value) * (size_t)(r->n - at));
    r->v[at] = v;
    r->n++;
}

FN(a_unshift) {
    UNUSED;
    NEED_ARR(0);
    insert_at(vm, ARR(0), 0, a[1]);
    return true;
}

FN(a_insert) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_ARR(0);
    NEED_INT(1);
    int at = as_int(a[1]);
    int64_t end = INT32_MAX;
    clamp_range(ARR(0), &at, &end);
    insert_at(vm, ARR(0), at, a[2]);
    return true;
}

/* The first equal element from a position on, or -1. */
static int index_of(Arr *r, Value v, int from) {
    for (int i = from; i < r->n; i++) {
        if (val_eq(arr_get(r, (size_t)i), v))
            return i;
    }
    return -1;
}

FN(a_remove) {
    UNUSED;
    NEED_ARR(0);
    Arr *r = ARR(0);
    int i = index_of(r, a[1], 0);
    *ret = BOOLV(i >= 0);
    if (i >= 0)
        erase_range(r, i, 1);
    return true;
}

FN(a_contains) {
    UNUSED;
    NEED_ARR(0);
    *ret = BOOLV(index_of(ARR(0), a[1], 0) >= 0);
    return true;
}

FN(a_index) {
    UNUSED;
    NEED_ARR(0);
    NEED_INT(2);
    int start = a[2].t == V_NULL ? 0 : as_int(a[2]);
    if (start < 0) {
        start += ARR(0)->n;
        if (start < 0)
            start = 0;
    }
    *ret = INTV(index_of(ARR(0), a[1], start));
    return true;
}

FN(a_last) {
    UNUSED;
    NEED_ARR(0);
    NEED_INT(2);
    Arr *r = ARR(0);
    int at = a[2].t == V_NULL ? r->n - 1 : as_int(a[2]);
    if (at < 0) {
        at += r->n;
        if (at < 0)
            at = 0;
    }
    if (at >= r->n)
        at = r->n - 1;
    while (at >= 0 && !val_eq(arr_get(r, (size_t)at), a[1]))
        at--;
    *ret = INTV(at); /* -1 when there is none */
    return true;
}

FN(a_copy) {
    UNUSED;
    NEED_ARR(0);
    vm_room(vm, (size_t)ARR(0)->n * sizeof(Value) + 256);
    Arr *source = ARR(0), *copy = arr_new(vm, source->n);
    if (source->n)
        copy_range(copy->v, source, 0, source->n);
    copy->n = source->n;
    *ret = OBJV(copy);
    return true;
}

FN(a_resize) {
    UNUSED;
    NOT_NULL(ARG(1));
    NEED_ARR(0);
    NEED_INT(1);
    return arr_resize(vm, ARR(0), as_int(a[1]));
}

/* Only programs started by the command line end like those of the reference. Embedded ones go on in
 * the library, which throws OutsideBounds. */
FN(a_invalid_blit) {
    UNUSED;
    if (!vm->invocation || vm->mac)
        return true;
    return vm_eval_error(vm, "Invalid_argument(\"Array.blit\")");
}

/* The flag tells a haxe.ds.Vector from an ordinary array. */
FN(a_fixed) {
    UNUSED;
    NEED_ARR(0);
    arr_unpack(vm, ARR(0));
    ARR(0)->h.flag = ARR_VECTOR;
    *ret = a[0];
    return true;
}

/* ---- StringBuf ---- */

FN(b_create) {
    UNUSED;
    *ret = OBJV(vm_alloc(vm, sizeof(BufO), O_BUF));
    return true;
}

/* s may not point into the buffer itself, which may move. */
static void append_text(VM *vm, BufO *b, const char *s, size_t n) {
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 32;
        while (cap < b->n + n)
            cap *= 2;
        b->s = mem_realloc(&vm->mem, b->s, cap);
        vm->bytes += cap - b->cap;
        b->cap = cap;
    }
    if (n)
        memcpy(b->s + b->n, s, n);
    b->n += n;
    for (size_t i = 0; i < n; i++)
        b->cps += ((unsigned char)s[i] & 0xC0u) != 0x80u;
}

#define NEED_BUF                                                                                   \
    do {                                                                                           \
        if (!is_obj(a[0], O_BUF))                                                                  \
            return vm_throw(vm, MSG_NULL_ACCESS);                                                  \
    } while (0)

FN(b_size) {
    UNUSED;
    NEED_BUF;
    *ret = INTV((int32_t)AS(BufO, a[0])->cps);
    return true;
}

FN(b_append) {
    UNUSED;
    NEED_BUF;
    NEED_STR(1);
    BufO *b = AS(BufO, a[0]);
    if (b->n + STR(1)->len > b->cap)
        vm_room(vm, (b->n + STR(1)->len) * 2 + 256);
    append_text(vm, b, STR(1)->s, STR(1)->len);
    return true;
}

FN(b_char) {
    UNUSED;
    NEED_BUF;
    NOT_NULL(ARG(1));
    char bytes[6];
    int c = as_int(a[1]);
    if (c < 0)
        return vm_eval_error(vm, "Invalid_argument(\"UChar.uint_chr\")");
    append_text(vm, AS(BufO, a[0]), bytes, (size_t)eval_encode((uint32_t)c, bytes));
    return true;
}

FN(b_contents) {
    UNUSED;
    NEED_BUF;
    vm_room(vm, AS(BufO, a[0])->n + 256);
    BufO *b = AS(BufO, a[0]);
    return ret_str(vm, ret, b->n ? b->s : "", b->n);
}

/* ---- maps ----
 *
 * What holds for a MapO between two calls:
 *   e[0..used)   the entries in the order they were added. A removed one stays as a hole, live is
 *                false then and both values are null. n counts the live ones
 *   bucket[nb]   nb is 0 or a power of two. The chain of a bucket starts with 1 + the index of an
 *                entry and goes on through next; 0 ends it. Exactly the live entries are linked,
 *                each in bucket hash & (nb - 1), the newest first
 *   hash         that of the key, never computed anew except by map_rehash
 *
 * The program sees the order of the chains: map_keys lists the keys of an Int map by them, as the
 * reference does. So every change to the buckets has to keep the order inside the chains, and their
 * number may not depend on anything but the history of the map. */

/* Never 0, which stands for a hash that has not been computed yet. */
uint32_t str_hash(Str *s) {
    if (!s->hash) {
        uint32_t h = 2166136261u;
        for (uint32_t i = 0; i < s->len; i++)
            h = (h ^ (unsigned char)s->s[i]) * 16777619u;
        s->hash = h ? h : 1;
    }
    return s->hash;
}

static uint32_t key_hash(MapO *m, Value k) {
    if (m->mode == MAP_INT)
        return (uint32_t)order_hash_int(as_int(k));
    if (k.t == V_OBJ && (k.u.o->kind == O_STR || k.u.o->kind == O_NATIVE_STRING))
        return str_hash(AS(Str, k));
    if (k.t == V_OBJ) /* objects never move */
        return (uint32_t)((uintptr_t)k.u.o >> 4) * 2654435761u >> 7;
    return (uint32_t)as_int(k) * 2654435761u;
}

/* The index of the entry with this key, whose hash is h, or -1. */
static int map_find(MapO *m, Value k, uint32_t h) {
    if (!m->nb)
        return -1;
    for (int i = m->bucket[h & (uint32_t)(m->nb - 1)]; i; i = m->e[i - 1].next) {
        if (m->e[i - 1].hash == h && val_eq(m->e[i - 1].k, k))
            return i - 1;
    }
    return -1;
}

/* Deals the entries out to nb buckets. Each one goes to the end of its new chain, so that entries
 * that shared a chain keep their order. Both allocations come before the first change. */
static void map_resize_buckets(VM *vm, MapO *m, int nb) {
    int *old = m->bucket, old_nb = m->nb;
    int *tail = mem_temp(&vm->mem, sizeof *tail * (size_t)nb);
    int *bucket = mem_alloc(&vm->mem, sizeof *bucket * (size_t)nb);
    memset(bucket, 0, sizeof *bucket * (size_t)nb);
    memset(tail, 0, sizeof *tail * (size_t)nb);
    for (int i = 0; i < old_nb; i++) {
        for (int e = old[i], next; e; e = next) {
            next = m->e[e - 1].next;
            m->e[e - 1].next = 0;
            uint32_t b = m->e[e - 1].hash & (uint32_t)(nb - 1);
            if (tail[b])
                m->e[tail[b] - 1].next = e;
            else
                bucket[b] = e;
            tail[b] = e;
        }
    }
    mem_free(&vm->mem, tail);
    mem_free(&vm->mem, old);
    vm->bytes += sizeof *bucket * (size_t)(nb - old_nb);
    m->bucket = bucket;
    m->nb = nb;
}

/* Closes the holes that removed entries have left. moved[i] is what a link i, 1 + an index, turns
 * into; no chain leads to a hole, so the 0 of those is never followed. */
static void map_compact(VM *vm, MapO *m) {
    int *moved = mem_temp(&vm->mem, sizeof *moved * (size_t)(m->used + 1));
    int count = 0;
    moved[0] = 0;
    for (int i = 0; i < m->used; i++) {
        moved[i + 1] = m->e[i].next != MAP_HOLE ? count + 1 : 0;
        if (m->e[i].next != MAP_HOLE)
            m->e[count++] = m->e[i];
    }
    for (int i = 0; i < count; i++)
        m->e[i].next = moved[m->e[i].next];
    for (int i = 0; i < m->nb; i++)
        m->bucket[i] = moved[m->bucket[i]];
    m->used = count;
    mem_free(&vm->mem, moved);
}

/* Adds or replaces. A key that is there already keeps its place. */
static void map_set(VM *vm, MapO *m, Value k, Value v) {
    if (m->mode == MAP_INT && k.t == V_FLOAT)
        k = INTV(as_int(k));
    uint32_t h = key_hash(m, k);
    int i = map_find(m, k, h);
    if (i >= 0) {
        m->e[i].v = v;
        return;
    }
    if (!m->nb)
        map_resize_buckets(vm, m, 16);
    if (m->used == m->cap) {
        if (m->n * 2 < m->used) {
            map_compact(vm, m);
        } else {
            int cap = m->cap ? m->cap * 2 : 2;
            m->e = mem_realloc(&vm->mem, m->e, sizeof *m->e * (size_t)cap);
            vm->bytes += sizeof *m->e * (size_t)(cap - m->cap);
            m->cap = cap;
        }
    }
    uint32_t b = h & (uint32_t)(m->nb - 1);
    m->e[m->used] = (MapEnt){.k = k, .v = v, .hash = h, .next = m->bucket[b]};
    m->bucket[b] = ++m->used;
    m->n++;
    if (m->n > m->nb * 2)
        map_resize_buckets(vm, m, m->nb * 2);
}

/* For I_MAPGET and the like: the index of the entry, -1 when there is none, or MAP_ODD_KEY for a
 * key that is not of the kind of the map, which the native has to convert or refuse. */
int map_index(MapO *m, Value k) {
    if (m->mode == MAP_INT) {
        if (k.t != V_INT)
            return MAP_ODD_KEY;
        if (!m->nb)
            return -1;
        const uint32_t h = (uint32_t)order_hash_int(k.u.i);
        for (int i = m->bucket[h & (uint32_t)(m->nb - 1)]; i; i = m->e[i - 1].next) {
            if (m->e[i - 1].k.u.i == k.u.i) /* every key is an int */
                return i - 1;
        }
        return -1;
    }
    if (m->mode == MAP_STR) {
        if (!is_obj(k, O_STR))
            return MAP_ODD_KEY;
        if (!m->nb)
            return -1;
        Str *s = AS(Str, k);
        const uint32_t h = str_hash(s);
        for (int i = m->bucket[h & (uint32_t)(m->nb - 1)]; i; i = m->e[i - 1].next) {
            if (m->e[i - 1].hash != h)
                continue;
            const Str *q = AS(Str, m->e[i - 1].k);
            if (q == s || (q->len == s->len && !memcmp(q->s, s->s, s->len)))
                return i - 1;
        }
        return -1;
    }
    return map_find(m, k, key_hash(m, k));
}

void map_put(VM *vm, MapO *m, Value k, Value v) {
    map_set(vm, m, k, v);
}

#define MAP(i) AS(MapO, a[i])
#define NEED_MAP                                                                                   \
    do {                                                                                           \
        if (!is_obj(a[0], O_MAP))                                                                  \
            return vm_throw(vm, MSG_NULL_ACCESS);                                                  \
    } while (0)
/* The map and its key, a[1]. For an Int map a Float in a[1] is made an Int. */
#define NEED_KEY                                                                                   \
    do {                                                                                           \
        NEED_MAP;                                                                                  \
        if (MAP(0)->mode == MAP_INT && a[1].t == V_FLOAT)                                          \
            a[1] = INTV(hx_f2i(a[1].u.f));                                                         \
        if (MAP(0)->mode == MAP_INT && a[1].t != V_INT)                                            \
            return vm_unexpected(vm, a[1], "int");                                                 \
        if (MAP(0)->mode == MAP_STR && !is_obj(a[1], O_STR))                                       \
            return vm_unexpected(vm, a[1], "string");                                              \
    } while (0)

FN(h_create) {
    UNUSED;
    MapO *m = (MapO *)vm_alloc(vm, sizeof *m, O_MAP);
    m->mode = as_int(a[0]);
    *ret = OBJV(m);
    return true;
}

FN(h_get) {
    UNUSED;
    NEED_KEY;
    int i = map_find(MAP(0), a[1], key_hash(MAP(0), a[1]));
    if (i >= 0)
        *ret = MAP(0)->e[i].v;
    return true;
}

FN(h_set) {
    UNUSED;
    NEED_KEY;
    map_set(vm, MAP(0), a[1], a[2]);
    return true;
}

FN(h_exists) {
    UNUSED;
    NEED_KEY;
    *ret = BOOLV(map_find(MAP(0), a[1], key_hash(MAP(0), a[1])) >= 0);
    return true;
}

FN(h_remove) {
    UNUSED;
    NEED_KEY;
    MapO *m = MAP(0);
    uint32_t h = key_hash(m, a[1]);
    int i = map_find(m, a[1], h);
    *ret = BOOLV(i >= 0);
    if (i < 0)
        return true;
    /* out of its chain; the entry itself stays as a hole */
    int *link = &m->bucket[h & (uint32_t)(m->nb - 1)];
    while (*link != i + 1)
        link = &m->e[*link - 1].next;
    *link = m->e[i].next;
    m->e[i].next = MAP_HOLE;
    m->e[i].k = m->e[i].v = NULLV;
    m->n--;
    return true;
}

/* For qsort over strings. */
static int compare_descending(const void *x, const void *y) {
    bool ok;
    return val_cmp(*(const Value *)y, *(const Value *)x, &ok);
}

/* The keys in the order of the reference: Int keys by the buckets from the last to the first and
 * within a chain from its end, strings descending, objects as they were added. */
static Arr *map_keys(VM *vm, MapO *m) {
    Arr *keys = arr_new(vm, m->n);
    if (m->mode == MAP_INT) {
        for (int i = 0; i < m->nb; i++) {
            for (int e = m->bucket[i]; e; e = m->e[e - 1].next)
                keys->v[keys->n++] = m->e[e - 1].k;
        }
        reverse(keys);
        return keys;
    }
    for (int i = 0; i < m->used; i++) {
        if (m->e[i].next != MAP_HOLE)
            keys->v[keys->n++] = m->e[i].k;
    }
    if (m->mode == MAP_STR && keys->n)
        qsort(keys->v, (size_t)keys->n, sizeof *keys->v, compare_descending);
    return keys;
}

FN(h_keys) {
    UNUSED;
    NEED_MAP;
    *ret = OBJV(map_keys(vm, MAP(0)));
    return true;
}

FN(h_clear) {
    UNUSED;
    NEED_MAP;
    MapO *m = MAP(0);
    m->n = m->used = 0;
    if (m->nb) {
        mem_free(&vm->mem, m->bucket);
        m->bucket = NULL;
        m->nb = 0;
    }
    return true;
}

FN(h_copy) {
    UNUSED;
    NEED_MAP;
    MapO *m = MAP(0), *copy = (MapO *)vm_alloc(vm, sizeof *copy, O_MAP);
    copy->mode = m->mode;
    if (m->nb) {
        copy->bucket = mem_alloc(&vm->mem, sizeof *copy->bucket * (size_t)m->nb);
        memcpy(copy->bucket, m->bucket, sizeof *copy->bucket * (size_t)m->nb);
        copy->e = mem_alloc(&vm->mem, sizeof *copy->e * (size_t)m->cap);
        memcpy(copy->e, m->e, sizeof *copy->e * (size_t)m->used);
        copy->nb = m->nb;
        copy->n = m->n;
        copy->used = m->used;
        copy->cap = m->cap;
        vm->bytes += sizeof *copy->bucket * (size_t)copy->nb + sizeof *copy->e * (size_t)copy->cap;
    }
    *ret = OBJV(copy);
    return true;
}

/* For a reload, which copies the values into the new program: m gets the entries, chains and holes
 * of the model, with null for every key and value. The caller fills them in and calls
 * map_rehash. */
void map_like(VM *vm, MapO *m, const MapO *model) {
    m->mode = model->mode;
    if (!model->nb)
        return;
    m->bucket = mem_alloc(&vm->mem, sizeof *m->bucket * (size_t)model->nb);
    memcpy(m->bucket, model->bucket, sizeof *m->bucket * (size_t)model->nb);
    m->nb = model->nb;
    if (!model->cap)
        return;
    m->e = mem_alloc(&vm->mem, sizeof *m->e * (size_t)model->cap);
    m->cap = model->cap;
    for (int i = 0; i < model->used; i++) {
        m->e[i] = model->e[i];
        m->e[i].k = m->e[i].v = NULLV;
    }
    m->used = model->used;
    m->n = model->n;
    vm->bytes += sizeof *m->bucket * (size_t)m->nb + sizeof *m->e * (size_t)m->cap;
}

/* Objects are found by their address, which is another one after copying. The other keys have kept
 * their hash, and with it the chains that map_like has copied. */
void map_rehash(VM *vm, MapO *m) {
    (void)vm;
    if (m->mode != MAP_OBJ)
        return;
    for (int i = 0; i < m->nb; i++)
        m->bucket[i] = 0;
    for (int i = 0; i < m->used; i++) {
        MapEnt *e = &m->e[i];
        if (e->next == MAP_HOLE)
            continue;
        e->hash = key_hash(m, e->k);
        int *bucket = &m->bucket[e->hash & (uint32_t)(m->nb - 1)];
        e->next = *bucket;
        *bucket = i + 1;
    }
}

FN(h_string) {
    UNUSED;
    NEED_MAP;
    Arr *keys = map_keys(vm, MAP(0));
    ROOT(vm, OBJV(keys));
    Buf b;
    buf_init(&b, &vm->mem);
    buf_putc(&b, '[');
    bool ok = true;
    for (int i = 0; i < keys->n && ok; i++) {
        Str *s;
        if (i)
            buf_putc(&b, ',');
        ok = to_str(vm, keys->v[i], &s);
        if (!ok)
            break;
        buf_put(&b, s->s, s->len);
        buf_puts(&b, " => ");
        /* looked up only now: a toString may have changed the map */
        int e = map_find(MAP(0), keys->v[i], key_hash(MAP(0), keys->v[i]));
        ok = to_str(vm, e >= 0 ? MAP(0)->e[e].v : NULLV, &s);
        if (ok)
            buf_put(&b, s->s, s->len);
    }
    buf_putc(&b, ']');
    vm->ntemps--;
    if (ok)
        ret_str(vm, ret, b.s, b.n);
    buf_free(&b);
    return ok;
}

/* ---- Reflect ---- */

/* For qsort over atoms, in the order in which the reference lists the names of fields. */
static int compare_order(const void *a, const void *b) {
    const Atom *x = *(Atom *const *)a, *y = *(Atom *const *)b;
    return (x->order > y->order) - (x->order < y->order);
}

/* An array of the names, sorted and each only once. */
static bool ret_sorted_names(VM *vm, Atom **names, int n, Value *ret) {
    Atom **sorted = mem_temp(&vm->mem, sizeof *sorted * (size_t)(n + 1));
    if (n)
        memcpy(sorted, names, sizeof *sorted * (size_t)n);
    qsort(sorted, (size_t)n, sizeof *sorted, compare_order);
    Arr *r = arr_new(vm, n);
    *ret = OBJV(r);
    for (int i = 0; i < n; i++) {
        if (!i || sorted[i] != sorted[i - 1])
            arr_push(vm, r, str_atom(vm, sorted[i]));
    }
    mem_free(&vm->mem, sorted);
    return true;
}

static bool make_enum(VM *vm, Ctor *ctor, Value args, Value *ret);

/* An enum constructor as a function value. The function is bound to a pair, which arrives in a[0]:
 * the enum and the number of the constructor. The arguments of the call follow. */
FN(ctor_call) {
    Arr *pair = AS(Arr, a[0]), *args = arr_new(vm, n);
    for (int i = 1; i < n; i++)
        arr_push(vm, args, a[i]);
    ROOT(vm, OBJV(args));
    bool ok = make_enum(vm, AS(Class, pair->v[0])->ctors[pair->v[1].u.i], OBJV(args), ret);
    vm->ntemps--;
    return ok;
}

Value vm_ctor_function(VM *vm, Ctor *ctor) {
    static Proto p = {.nargs = 1, .native = ctor_call, .varargs = true, .cls = ""};
    Arr *pair = arr_new(vm, 2);
    arr_push(vm, pair, OBJV(ctor->en));
    arr_push(vm, pair, INTV(ctor->index));
    ROOT(vm, OBJV(pair));
    FuncO *f = func_new(vm, &p, 0);
    vm->ntemps--;
    f->self = OBJV(pair);
    f->bound = true;
    return OBJV(f);
}

FN(r_field) {
    UNUSED;
    if (a[0].t == V_NULL)
        return true;
    NEED_STR(1);
    return vm_get_field(vm, a[0], str_to_atom(vm, STR(1)), ret);
}

/* Whether setField may pass this on. Values other than objects and classes are left to
 * vm_set_field, which knows what to do or to throw. */
static bool is_settable(Value target, Atom *name) {
    if (is_obj(target, O_INST)) {
        Entry *e = table_get(&AS(Inst, target)->cls->inst, name);
        return e && e->kind == E_FIELD_;
    }
    if (is_obj(target, O_CLASS)) {
        Entry *e = table_get(&AS(Class, target)->stat, name);
        return e && (e->kind == E_STATIC || e->kind == E_SMETHOD);
    }
    return true;
}

FN(r_set) {
    UNUSED;
    if (a[0].t == V_NULL)
        return vm_throw(vm, MSG_NULL_ACCESS);
    NEED_STR(1);
    Atom *name = str_to_atom(vm, STR(1));
    if (!is_settable(a[0], name))
        return true; /* passed over in silence */
    return vm_set_field(vm, a[0], name, a[2]);
}

FN(r_has) {
    UNUSED;
    *ret = BOOLV(false);
    NEED_STR(1);
    if (a[0].t != V_OBJ)
        return true;
    Atom *name = str_to_atom(vm, STR(1));
    if (is_obj(a[0], O_ANON)) {
        *ret = BOOLV(anon_get(AS(AnonO, a[0]), name) != NULL);
        return true;
    }
    if (is_obj(a[0], O_CLASS)) {
        Class *c = AS(Class, a[0]);
        *ret = BOOLV(table_get(&c->stat, name) != NULL ||
                     (c->meta && !strcmp(name->s, "__meta__")));
        for (int i = 0; i < c->nctors; i++) {
            if (c->ctors[i]->name == name)
                *ret = BOOLV(true);
        }
        return true;
    }
    Class *c = class_of(vm, a[0]);
    *ret = BOOLV(c && !is_obj(a[0], O_STR) && !is_obj(a[0], O_ARR) &&
                 (table_get(&c->inst, name) != NULL ||
                  (name == vm->a_length && !is_obj(a[0], O_INST))));
    return true;
}

/* Static fields; an enum has its constructors. */
static bool ret_static_names(VM *vm, Class *c, Value *ret) {
    Atom **names = mem_temp(&vm->mem, sizeof *names * (size_t)(c->nsfields + c->nctors + 1));
    int n = 0;
    for (int i = 0; i < c->nsfields; i++)
        names[n++] = c->sfields[i];
    for (int i = 0; i < c->nctors; i++)
        names[n++] = c->ctors[i]->name;
    if (c->meta)
        names[n++] = atom(vm->at, "__meta__");
    ret_sorted_names(vm, names, n, ret);
    mem_free(&vm->mem, names);
    return true;
}

FN(r_fields) {
    UNUSED;
    if (is_obj(a[0], O_ANON))
        return ret_sorted_names(vm, AS(AnonO, a[0])->k, AS(AnonO, a[0])->n, ret);
    if (is_obj(a[0], O_INST)) {
        /* the classes around a built-in value, such as the maps, do not show it */
        Inst *o = AS(Inst, a[0]);
        bool hides_fields = o->cls->closed || (o->cls->nfields == 1 && is_obj(o->f[0], O_MAP));
        return ret_sorted_names(vm, o->cls->fnames, hides_fields ? 0 : o->cls->nfields, ret);
    }
    if (is_obj(a[0], O_STR) || is_obj(a[0], O_ARR))
        return ret_sorted_names(vm, &vm->a_length, 1, ret);
    if (is_obj(a[0], O_CLASS))
        return ret_static_names(vm, AS(Class, a[0]), ret);
    if (a[0].t == V_BOOL || a[0].t == V_INT || a[0].t == V_FLOAT || is_obj(a[0], O_ENUM) ||
        is_obj(a[0], O_FUNC))
        return vm_unexpected(vm, a[0], "object");
    return ret_sorted_names(vm, NULL, 0, ret);
}

/* The keys of a map or the field names of an object, NULL for any other value. */
Arr *keys_of(VM *vm, Value v) {
    Value r = NULLV;
    if (is_obj(v, O_INST) && AS(Inst, v)->cls->nfields == 1 && is_obj(AS(Inst, v)->f[0], O_MAP))
        return map_keys(vm, AS(MapO, AS(Inst, v)->f[0]));
    if (!is_obj(v, O_ANON) && !(is_obj(v, O_INST) && !AS(Inst, v)->cls->closed))
        return NULL;
    return r_fields(vm, &v, 1, &r) ? AS(Arr, r) : NULL;
}

FN(r_is_fn) {
    UNUSED;
    *ret = BOOLV(is_obj(a[0], O_FUNC));
    return true;
}

FN(r_is_obj) {
    UNUSED;
    *ret = BOOLV(a[0].t == V_OBJ && a[0].u.o->kind != O_FUNC && a[0].u.o->kind != O_ENUM);
    return true;
}

FN(r_is_enum) {
    UNUSED;
    *ret = BOOLV(is_obj(a[0], O_ENUM));
    return true;
}

FN(r_call) {
    UNUSED;
    NEED_ARR(2);
    int count = ARR(2)->n;
    if (count > 60)
        return vm_throw(vm, MSG_TOO_MANY_ARGUMENTS);
    Value args[64];
    if (count)
        copy_range(args, ARR(2), 0, count);
    return vm_run(vm, a[1], args, count, ret);
}

FN(r_compare) {
    UNUSED;
    bool ok;
    if (val_eq(a[0], a[1])) {
        *ret = INTV(0);
        return true;
    }
    int order = val_cmp(a[0], a[1], &ok);
    *ret = INTV(ok ? order : -1); /* -1 too for what has no order */
    return true;
}

FN(r_compare_m) {
    UNUSED;
    bool equal = false;
    if (is_obj(a[0], O_FUNC) && is_obj(a[1], O_FUNC)) {
        /* every obj.method makes a new function value: equal is the same code and receiver */
        FuncO *x = AS(FuncO, a[0]), *y = AS(FuncO, a[1]);
        equal = x == y || (x->p == y->p && x->ncap == 0 && y->ncap == 0 && x->bound == y->bound &&
                           val_eq(x->self, y->self));
    } else if (a[0].t == a[1].t) {
        if (a[0].t == V_OBJ)
            equal = a[0].u.o == a[1].u.o;
        else if (a[0].t == V_BOOL)
            equal = a[0].u.i == a[1].u.i;
        else
            equal = a[0].t == V_NULL; /* two numbers are never the same method */
    }
    *ret = BOOLV(equal);
    return true;
}

FN(r_delete) {
    UNUSED;
    NEED_STR(1);
    *ret = BOOLV(false);
    if (!is_obj(a[0], O_ANON))
        return true;
    AnonO *o = AS(AnonO, a[0]);
    Atom *name = str_to_atom(vm, STR(1));
    for (int i = 0; i < o->n; i++) {
        if (o->k[i] != name)
            continue;
        o->n--;
        memmove(o->k + i, o->k + i + 1, sizeof *o->k * (size_t)(o->n - i));
        memmove(o->v + i, o->v + i + 1, sizeof *o->v * (size_t)(o->n - i));
        *ret = BOOLV(true);
        return true;
    }
    return true;
}

FN(r_copy) {
    UNUSED;
    if (a[0].t == V_NULL)
        return true;
    if (a[0].t != V_OBJ || is_obj(a[0], O_ENUM) || is_obj(a[0], O_FUNC) || is_obj(a[0], O_CLASS))
        return vm_unexpected(vm, a[0], "object");
    if (!is_obj(a[0], O_ANON)) { /* only anonymous objects are copied */
        *ret = a[0];
        return true;
    }
    AnonO *o = AS(AnonO, a[0]), *copy = anon_new(vm, o->n);
    for (int i = 0; i < o->n; i++)
        anon_set(vm, copy, o->k[i], o->v[i]);
    *ret = OBJV(copy);
    return true;
}

/* What makeVarArgs returns: calls the function it is bound to, a[0], with one array of all the
 * arguments. */
FN(var_args_call) {
    Arr *list = arr_new(vm, n);
    for (int i = 1; i < n; i++)
        arr_push(vm, list, a[i]);
    Value v = OBJV(list), f = a[0];
    ROOT(vm, v);
    bool ok = vm_run(vm, f, &v, 1, ret);
    vm->ntemps--;
    return ok;
}

FN(r_varargs) {
    UNUSED;
    static Proto p = {.nargs = 1, .native = var_args_call, .varargs = true, .cls = ""};
    FuncO *f = func_new(vm, &p, 0);
    f->self = a[0];
    f->bound = true;
    *ret = OBJV(f);
    return true;
}

/* ---- Type ----
 *
 * A Class object stands for an enum too; its kind is CK_ENUM then. */

#define CLS(i) AS(Class, a[i])
#define NEED_CLS(i)                                                                                \
    do {                                                                                           \
        if (!is_obj(a[i], O_CLASS))                                                                \
            return vm_unexpected(vm, a[i], "Class");                                               \
    } while (0)

FN(t_class) {
    UNUSED;
    Class *c = class_of(vm, a[0]);
    if (c)
        *ret = OBJV(c);
    return true;
}

FN(t_enum) {
    UNUSED;
    if (is_obj(a[0], O_ENUM))
        *ret = OBJV(AS(EnumV, a[0])->c->en);
    return true;
}

FN(t_super) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS))
        return true;
    if (CLS(0)->super)
        *ret = OBJV(CLS(0)->super);
    return true;
}

FN(t_enum_name) {
    UNUSED;
    if (is_obj(a[0], O_CLASS) && CLS(0)->kind == CK_ENUM)
        *ret = str_atom(vm, CLS(0)->name);
    return true;
}

FN(t_name) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS) || CLS(0)->kind == CK_ENUM)
        return true;
    *ret = str_atom(vm, CLS(0)->name);
    return true;
}

/* Leaves null when there is no class, or with only_enums no enum, called a[0]. */
static bool ret_class_named(VM *vm, Value *a, Value *ret, bool only_enums) {
    NEED_STR(0);
    Program *p = &vm->pr;
    for (int i = 0; i < p->classes.n; i++) {
        Class *c = p->classes.v[i];
        if (p->eof_elided && !strcmp(c->name->s, "haxe.io.Eof"))
            continue;
        if ((!only_enums || c->kind == CK_ENUM) && c->name->len == STR(0)->len &&
            !memcmp(c->name->s, STR(0)->s, STR(0)->len)) {
            *ret = OBJV(c);
            return true;
        }
    }
    return true;
}

FN(t_resolve) {
    UNUSED;
    return ret_class_named(vm, a, ret, false);
}

FN(t_resolve_e) {
    UNUSED;
    return ret_class_named(vm, a, ret, true);
}

FN(t_create) {
    UNUSED;
    NEED_CLS(0);
    NEED_ARR(1);
    int count = ARR(1)->n;
    Value args[60];
    if (count > 60)
        return vm_throw(vm, MSG_TOO_MANY_CONSTRUCTOR_ARGUMENTS);
    if (count)
        copy_range(args, ARR(1), 0, count);
    /* arrays, vectors and strings are no instances of their class */
    if (CLS(0) == vm->pr.c_array) {
        *ret = OBJV(arr_new(vm, 0));
        return true;
    }
    if (CLS(0) == vm->pr.c_vector && CLS(0)->ctor)
        return vm_call_proto(vm, CLS(0)->ctor, args, count, ret);
    if (CLS(0) == vm->pr.c_string) {
        *ret = count ? args[0] : NULLV;
        return true;
    }
    if (!CLS(0)->ctor)
        return vm_throw(vm, "%s has no constructor", CLS(0)->name->s);
    return vm_new(vm, CLS(0), args, count, ret);
}

FN(t_empty) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS) || CLS(0)->kind == CK_ENUM)
        return true;
    if (CLS(0) == vm->pr.c_string)
        return ret_str(vm, ret, "", 0);
    if (CLS(0) == vm->pr.c_array) {
        *ret = OBJV(arr_new(vm, 0));
    } else if (CLS(0) == vm->pr.c_vector) {
        Arr *vector = arr_new(vm, 0);
        vector->h.flag = ARR_VECTOR; /* see a_fixed */
        *ret = OBJV(vector);
    } else {
        *ret = OBJV(inst_new(vm, CLS(0)));
    }
    return true;
}

/* The value of a constructor with an array of arguments, or null for none. A constructor without
 * parameters has one single value, made when it is needed first. */
static bool make_enum(VM *vm, Ctor *ctor, Value args, Value *ret) {
    if (args.t != V_NULL && !is_obj(args, O_ARR))
        return vm_unexpected(vm, args, "array");
    int have = args.t == V_NULL ? 0 : AS(Arr, args)->n;
    if (!ctor->args) {
        if (have)
            return vm_unexpected(vm, args, "array");
        if (ctor->single.t == V_NULL)
            ctor->single = OBJV(vm_new_enum(vm, ctor, 0));
        *ret = ctor->single;
        return true;
    }
    if (args.t == V_NULL)
        return vm_throw(vm, MSG_NULL_ACCESS);
    /* Macro decoders consume a fixed schema. Runtime reflection instead
     * preserves the supplied argument vector, as in Haxe eval. */
    if (vm->mac) {
        bool fits = have <= ctor->n;
        for (int i = have; i < ctor->n && fits; i++)
            fits = have && ctor->opt && ctor->opt[i];
        if (!fits)
            return vm_throw(vm, "Invalid number of parameters for enum constructor");
    }
    EnumV *e = vm_new_enum(vm, ctor, have);
    for (int i = 0; i < have; i++)
        e->a[i] = arr_get(AS(Arr, args), (size_t)i);
    *ret = OBJV(e);
    return true;
}

FN(t_create_enum) {
    UNUSED;
    NEED_CLS(0);
    NEED_STR(1);
    for (int i = 0; i < CLS(0)->nctors; i++) {
        if (!strcmp(CLS(0)->ctors[i]->name->s, STR(1)->s))
            return make_enum(vm, CLS(0)->ctors[i], a[2], ret);
    }
    return vm_throw(vm, MSG_NULL_ACCESS);
}

FN(t_create_index) {
    UNUSED;
    NEED_CLS(0);
    int i = as_int(a[1]);
    if (i < 0 || i >= CLS(0)->nctors)
        return vm_throw(vm, "Invalid enum index %d", i);
    return make_enum(vm, CLS(0)->ctors[i], a[2], ret);
}

FN(t_inst_fields) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS))
        return true;
    int count = 0;
    for (Class *c = CLS(0); c; c = c->super)
        count += c->nifields;
    Atom **names = mem_temp(&vm->mem, sizeof *names * (size_t)(count + 1));
    count = 0;
    for (Class *c = CLS(0); c; c = c->super) {
        for (int i = 0; i < c->nifields; i++)
            names[count++] = c->ifields[i];
    }
    ret_sorted_names(vm, names, count, ret); /* an overridden method is there twice */
    mem_free(&vm->mem, names);
    return true;
}

FN(t_class_fields) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS))
        return true;
    return ret_static_names(vm, CLS(0), ret);
}

FN(t_constructs) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS) || CLS(0)->kind != CK_ENUM)
        return true;
    Arr *r = arr_new(vm, CLS(0)->nctors);
    *ret = OBJV(r);
    for (int i = 0; i < CLS(0)->nctors; i++)
        arr_push(vm, r, str_atom(vm, CLS(0)->ctors[i]->name));
    return true;
}

/* The values of all constructors without parameters. */
FN(t_all) {
    UNUSED;
    if (!is_obj(a[0], O_CLASS))
        return true;
    Arr *r = arr_new(vm, CLS(0)->nctors);
    *ret = OBJV(r);
    for (int i = 0; i < CLS(0)->nctors; i++) {
        if (CLS(0)->ctors[i]->args)
            continue;
        Value v;
        make_enum(vm, CLS(0)->ctors[i], NULLV, &v);
        arr_push(vm, r, v);
    }
    return true;
}

/* The number of the constructor of ValueType that describes a value: Type.typeof in Type.hx of the
 * standard library reads it. */
static int type_code(Value v) {
    switch (v.t) {
    case V_NULL: return 0;
    case V_INT: return 1;
    case V_FLOAT: return 2;
    case V_BOOL: return 3;
    default: break;
    }
    switch (v.u.o->kind) {
    case O_ANON:
    case O_CLASS: return 4;
    case O_FUNC: return 5;
    case O_INST:
    case O_STR:
    case O_ARR: return 6;
    case O_ENUM: return 7;
    default: return 8;
    }
}

FN(t_code) {
    UNUSED;
    *ret = INTV(type_code(a[0]));
    return true;
}

/* The class or enum that belongs to the codes 6 and 7. */
FN(t_owner) {
    return is_obj(a[0], O_ENUM) ? t_enum(vm, a, n, ret) : t_class(vm, a, n, ret);
}

/* Compares enum values by constructor and arguments, however deep. The depth ends a value that
 * contains itself. */
static bool enums_equal(Value a, Value b, int depth) {
    if (!is_obj(a, O_ENUM) || !is_obj(b, O_ENUM) || depth >= 1000)
        return val_eq(a, b);
    EnumV *x = AS(EnumV, a), *y = AS(EnumV, b);
    if (x == y)
        return true;
    if (x->c != y->c || x->n != y->n)
        return false;
    for (int i = 0; i < x->n; i++) {
        if (!enums_equal(x->a[i], y->a[i], depth + 1))
            return false;
    }
    return true;
}

FN(t_enum_eq) {
    UNUSED;
    *ret = BOOLV(enums_equal(a[0], a[1], 0));
    return true;
}

#define NEED_ENUM(i)                                                                               \
    do {                                                                                           \
        if (!is_obj(a[i], O_ENUM))                                                                 \
            return vm_unexpected(vm, a[i], "enum value");                                          \
    } while (0)

FN(t_ctor) {
    UNUSED;
    NEED_ENUM(0);
    *ret = str_atom(vm, AS(EnumV, a[0])->c->name);
    return true;
}

FN(t_params) {
    UNUSED;
    NEED_ENUM(0);
    EnumV *e = AS(EnumV, a[0]);
    Arr *r = arr_new(vm, e->n);
    for (int i = 0; i < e->n; i++)
        arr_push(vm, r, e->a[i]);
    *ret = OBJV(r);
    return true;
}

FN(t_index) {
    UNUSED;
    NEED_ENUM(0);
    *ret = INTV(AS(EnumV, a[0])->c->index);
    return true;
}

/* ---- the table ----
 *
 * Class and function as the standard library declares them. The compiler looks every body-less
 * declaration up once, so the order does not matter. */

static const struct {
    const char *name;
    Native fn;
} table[] = {
    {"Sys.print", sys_print},
    {"Sys.println", sys_println},
    {"Sys.args", sys_args},
    {"Sys.getEnv", sys_env},
    {"Sys.sleep", sys_sleep},
    {"Sys.systemName", sys_name},
    {"Sys.exit", sys_exit},
    {"Sys.time", sys_time},
    {"Sys.cpuTime", sys_cpu},
    {"Std.string", std_string},
    {"Std.is", std_is},
    {"Std.isOfType", std_is},
    {"Std.int", std_int},
    {"Std.parseInt", std_parse_int},
    {"Std.parseFloat", std_parse_float},
    {"Std.random", std_random},
    {"Math.abs", m_abs},
    {"Math.min", m_min},
    {"Math.max", m_max},
    {"Math.sin", m_sin},
    {"Math.cos", m_cos},
    {"Math.tan", m_tan},
    {"Math.asin", m_asin},
    {"Math.acos", m_acos},
    {"Math.atan", m_atan},
    {"Math.atan2", m_atan2},
    {"Math.exp", m_exp},
    {"Math.log", m_log},
    {"Math.pow", m_pow},
    {"Math.sqrt", m_sqrt},
    {"Math.round", m_round},
    {"Math.floor", m_floor},
    {"Math.ceil", m_ceil},
    {"Math.random", m_random},
    {"Math.ffloor", m_ffloor},
    {"Math.fceil", m_fceil},
    {"Math.fround", m_fround},
    {"Math.isFinite", m_finite},
    {"Math.isNaN", m_nan},
    {"String.new", s_new},
    {"String.toUpperCase", s_upper},
    {"String.toLowerCase", s_lower},
    {"String.charAt", s_char_at},
    {"String.charCodeAt", s_code_at},
    {"String.indexOf", s_index},
    {"String.lastIndexOf", s_last},
    {"String.split", s_split},
    {"String.substr", s_substr},
    {"String.substring", s_substring},
    {"String.toString", s_self},
    {"String.fromCharCode", s_from_code},
    {"StringTools.urlEncode", st_url_enc},
    {"StringTools.urlDecode", st_url_dec},
    {"Array.concat", a_concat},
    {"Array.join", a_join},
    {"Array.pop", a_pop},
    {"Array.push", native_array_push},
    {"Array.reverse", a_reverse},
    {"Array.shift", a_shift},
    {"Array.slice", a_slice},
    {"Array.splice", a_splice},
    {"Array.toString", std_string},
    {"Array.unshift", a_unshift},
    {"Array.insert", a_insert},
    {"Array.remove", a_remove},
    {"Array.contains", a_contains},
    {"Array.indexOf", a_index},
    {"Array.lastIndexOf", a_last},
    {"Array.copy", a_copy},
    {"Array.resize", a_resize},
    {"haxe.ds.Vector.invalidBlit", a_invalid_blit},
    {"haxe.ds._Vector.Vector_Impl_.invalidBlit", a_invalid_blit},
    {"haxe.ds.Vector.fixed", a_fixed},
    {"haxe.ds._Vector.Vector_Impl_.fixed", a_fixed},
    {"StringBuf.create", b_create},
    {"StringBuf.size", b_size},
    {"StringBuf.append", b_append},
    {"StringBuf.appendChar", b_char},
    {"StringBuf.contents", b_contents},
    {"haxe.ds.NativeMap.create", h_create},
    {"haxe.ds.NativeMap.get", h_get},
    {"haxe.ds.NativeMap.set", h_set},
    {"haxe.ds.NativeMap.exists", h_exists},
    {"haxe.ds.NativeMap.remove", h_remove},
    {"haxe.ds.NativeMap.keys", h_keys},
    {"haxe.ds.NativeMap.clear", h_clear},
    {"haxe.ds.NativeMap.copy", h_copy},
    {"haxe.ds.NativeMap.toString", h_string},
    {"Reflect.hasField", r_has},
    {"Reflect.field", r_field},
    {"Reflect.setField", r_set},
    {"Reflect.callMethod", r_call},
    {"Reflect.fields", r_fields},
    {"Reflect.isFunction", r_is_fn},
    {"Reflect.compare", r_compare},
    {"Reflect.compareMethods", r_compare_m},
    {"Reflect.isObject", r_is_obj},
    {"Reflect.isEnumValue", r_is_enum},
    {"Reflect.deleteField", r_delete},
    {"Reflect.copy", r_copy},
    {"Reflect.makeVarArgs", r_varargs},
    {"haxe.NativeStackTrace.frames", vm_frames},
    {"Type.getClass", t_class},
    {"Type.getEnum", t_enum},
    {"Type.getSuperClass", t_super},
    {"Type.getClassName", t_name},
    {"Type.getEnumName", t_enum_name},
    {"Type.resolveClass", t_resolve},
    {"Type.resolveEnum", t_resolve_e},
    {"Type.createInstance", t_create},
    {"Type.createEmptyInstance", t_empty},
    {"Type.createEnum", t_create_enum},
    {"Type.createEnumIndex", t_create_index},
    {"Type.getInstanceFields", t_inst_fields},
    {"Type.getClassFields", t_class_fields},
    {"Type.getEnumConstructs", t_constructs},
    {"Type.typeCode", t_code},
    {"Type.typeOwner", t_owner},
    {"Type.enumEq", t_enum_eq},
    {"Type.enumConstructor", t_ctor},
    {"Type.enumParameters", t_params},
    {"Type.enumIndex", t_index},
    {"Type.allEnums", t_all},
};

/* NULL when there is no such function. */
Native native_find(const char *name) {
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        if (!strcmp(table[i].name, name))
            return table[i].fn;
    }
    Native f = io_native(name);
    return f ? f : macro_native(name);
}
