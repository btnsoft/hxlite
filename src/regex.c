/* Regular expressions in the dialect of PCRE2 over UTF-8 text, for EReg.
 *
 * re_new() compiles a pattern into a program of small operations, see OpKind. re_exec() runs it
 * with a backtracking matcher, see match_from(). Options are baked into the operations, so the
 * matcher needs the text and the program only.
 *
 * A compiled expression is a BytesO that holds the Regex followed by its operations, ranges and
 * sets. It has no pointers into itself, so nothing has to be done when the VM frees it.
 *
 * Limits: 60000 operations, groups nested 200 deep, 64 named groups; a match gives up after
 * 200 million operations or 200 nested runs. All offsets into pattern and text count bytes.
 *
 * Sections: program, building it, escapes and classes, quantifiers, groups, sequences,
 * properties of characters, matching, a needed character, functions of the VM. */
#include "vm.h"
#include "unicode.h"

#include <stdlib.h>
#include <string.h>

/* tools/Amalgamate.hx looks for this macro as it is written here. */
#define FN(name) bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret
#define REGEX_BYTES(i) AS(BytesO, a[i])
#define NEED_REGEX(i)                                                                              \
    do {                                                                                           \
        if (!is_obj(a[i], O_BYTES) || !REGEX_BYTES(i)->regex)                                      \
            return vm_throw(vm, "Null Access");                                                    \
    } while (0)

/* ---- program ---- */

/* ORDER REGEX_OP: a new operation has to be known to match_from(); has_target() and avoidable()
 * when it can continue somewhere else than behind itself; ignore_case() when it compares
 * characters.
 *
 * Operations with the members x and y of Op. A target is the index of an operation. What says
 * "nested" is followed by operations of its own up to an R_MATCH, x is the target behind that. */
typedef enum OpKind {
    /* read one character; with y set, letters match in every case */
    R_CHAR,         /* x: the character */
    R_ANY,          /* anything but a line feed */
    R_ALL,          /* anything */
    R_SET,          /* x: index of a Set */
    /* control flow */
    R_SPLIT,        /* go on at x, and at y when that fails */
    R_JMP,          /* go on at x */
    R_SAVE,         /* x: 2 * group where it starts, 2 * group + 1 where it ends */
    /* read nothing, test the place */
    R_BOL,          /* ^ with option m: start of a line */
    R_EOL,          /* $ with option m: end of a line */
    R_BOT,          /* ^ and \A: start of the text */
    R_EOT,          /* \z: end of the text */
    R_EOTN,         /* $ and \Z: the same, or in front of a last line feed */
    R_WORD,         /* \b */
    R_NWORD,        /* \B */
    R_START,        /* \G: where the search began */
    /* groups */
    R_BACK,         /* x: the group whose text has to follow; y as above */
    R_CALL,         /* x: the group whose operations are run here, 0 for the whole pattern */
    R_COND,         /* go on behind it when group y has matched, else at x */
    R_LOOK,         /* nested: lookahead, turned around by neg */
    R_BEHIND,       /* nested: lookbehind, turned around by neg */
    R_ATOM,         /* nested: atomic group, its alternatives are forgotten */
    /* loops without an upper bound */
    R_MARK,         /* x: number of the loop; a round starts */
    R_CHECK,        /* x: number of the loop; ends it after a round that read nothing */
    /* the rest */
    R_CLUSTER,      /* \X: a character with its combining marks */
    R_KEEP,         /* \K: the match starts here */
    R_FAIL,         /* never matches; no pattern produces it so far */
    R_MATCH         /* the end of the program or of a nested part */
} OpKind;

typedef struct Op {
    uint8_t k;      /* OpKind */
    bool neg;       /* R_LOOK, R_BEHIND */
    int x, y;
} Op;

/* Character classes that need more than a list of ranges. The numbers from P_CAT on are general
 * categories (CAT_*), those from P_MAJOR on their first letters, those from P_SCRIPT on scripts. */
enum {
    P_CAT,
    P_MAJOR = 32,
    P_WORD = 40, P_SPACE, P_DIGIT, P_ALPHA, P_ALNUM, P_PUNCT, P_PRINT, P_GRAPH, P_CASED,
    P_HSPACE, P_VSPACE, P_ANY,
    P_SCRIPT = 64
};
#define PROP 0x80000000u
#define PROP_NOT 0x40000000u

/* Characters lo .. hi, or with PROP set in lo the class in its low bits, with PROP_NOT all
 * others. */
typedef struct Range {
    uint32_t lo, hi;
} Range;

/* n ranges from at on; neg: any character outside of them. */
typedef struct Set {
    int at, n;
    bool neg;
} Set;

typedef struct Regex {
    /* Owned while compiling and while matching. In a stored expression they are stale, see
     * load_program(). */
    Op *op;
    int nop, cop;
    Range *range;
    int nrange, crange;
    Set *set;
    int nset, cset;
    int groups;                 /* capturing ones, without the whole match */
    int marks;                  /* loops with an R_MARK */
    int must;                   /* a byte every match contains, 0 when none is known */
    bool icase, multi, dotall, spaced, global;      /* options at the place being compiled */
} Regex;

/* Sizes in bytes of the parts behind a stored Regex. */
typedef struct Layout {
    size_t ops, ranges, sets;
} Layout;

static Layout layout_of(const Regex *r) {
    return (Layout){sizeof *r->op * (size_t)r->nop, sizeof *r->range * (size_t)r->nrange,
                    sizeof *r->set * (size_t)r->nset};
}

/* ---- building it ---- */

typedef struct GroupName {
    int at, len, group;         /* its place in the pattern */
} GroupName;

/* State of the compiler. It goes on after a mistake where that is simpler and looks at err
 * before it relies on what was emitted. */
typedef struct Build {
    VM *vm;
    Regex *re;
    const char *s;              /* the pattern, n bytes, read up to i */
    int i, n;
    const char *err;            /* the first mistake or NULL */
    int err_at;
    int depth;                  /* open groups */
    int behind;                 /* offset + 1 of the lookbehind being read */
    int max_ref, ref_at;        /* highest group referred to, checked at the end */
    GroupName names[64];
    int nnames;
    int quoted;                 /* end of a \Q...\E stretch */
} Build;

static void fail(Build *c, int at, const char *msg) {
    if (c->err)
        return;
    c->err = msg;
    c->err_at = at;
}

/* Room for one more element behind the n that v has. first is the capacity to begin with. */
static void *reserve(Build *c, void *v, int n, int *cap, int first, size_t size) {
    if (n < *cap)
        return v;
    *cap = *cap ? *cap * 2 : first;
    return mem_realloc(&c->vm->mem, v, size * (size_t)*cap);
}

/* Returns the index of the operation. Pointers into the program end here. */
static int emit(Build *c, OpKind k, int x, int y) {
    Regex *r = c->re;
    if (r->nop > 60000) {
        fail(c, c->i, "regular expression is too large");
        return 0;
    }
    r->op = reserve(c, r->op, r->nop, &r->cop, 32, sizeof *r->op);
    r->op[r->nop] = (Op){(uint8_t)k, false, x, y};
    return r->nop++;
}

static void add_range(Build *c, uint32_t lo, uint32_t hi) {
    Regex *r = c->re;
    r->range = reserve(c, r->range, r->nrange, &r->crange, 16, sizeof *r->range);
    r->range[r->nrange++] = (Range){lo, hi};
}

static void add_property(Build *c, int property, bool neg) {
    add_range(c, PROP | (neg ? PROP_NOT : 0) | (uint32_t)property, 0);
}

/* The ranges added until end_set() belong to the new set. */
static int begin_set(Build *c) {
    Regex *r = c->re;
    r->set = reserve(c, r->set, r->nset, &r->cset, 8, sizeof *r->set);
    r->set[r->nset] = (Set){r->nrange, 0, false};
    return r->nset++;
}

static void end_set(Build *c, int id, bool neg) {
    Set *set = &c->re->set[id];
    set->n = c->re->nrange - set->at;
    set->neg = neg;
}

/* Whether x is a target. y is one for R_SPLIT only. */
static bool has_target(int k) {
    return k == R_SPLIT || k == R_JMP || k == R_LOOK || k == R_BEHIND || k == R_ATOM || k == R_COND;
}

/* Adds by to the targets of an operation that lie at from or behind it. */
static void move_targets(Op *o, int from, int by) {
    if (has_target(o->k) && o->x >= from)
        o->x += by;
    if (o->k == R_SPLIT && o->y >= from)
        o->y += by;
}

/* Opens a gap of one operation at from, for one that is only known to be needed now. */
static void open_gap(Build *c, int from) {
    emit(c, R_JMP, 0, 0);
    if (c->err)
        return;
    Regex *r = c->re;
    memmove(r->op + from + 1, r->op + from, sizeof *r->op * (size_t)(r->nop - 1 - from));
    for (int i = from + 1; i < r->nop; i++)
        move_targets(&r->op[i], from, 1);
}

/* Appends a copy of the operations from .. to, which only jump among themselves and to to. */
static void copy_ops(Build *c, int from, int to) {
    int by = c->re->nop - from;
    for (int i = from; i < to && !c->err; i++) {
        Op o = c->re->op[i];
        if (has_target(o.k))
            o.x += by;
        if (o.k == R_SPLIT)
            o.y += by;
        int id = emit(c, o.k, o.x, o.y);
        c->re->op[id].neg = o.neg;
    }
}

/* ---- escapes and classes ---- */

/* The byte ahead, 0 at the end. */
static char at(const Build *c) {
    return c->i < c->n ? c->s[c->i] : 0;
}

/* Whether there is a byte k places behind it. */
static bool more(const Build *c, int k) {
    return c->i + k < c->n;
}

static bool accept(Build *c, char ch) {
    if (at(c) != ch)
        return false;
    c->i++;
    return true;
}

/* Whether a backslash and this letter are ahead. */
static bool at_escape(const Build *c, char letter) {
    return at(c) == '\\' && more(c, 1) && c->s[c->i + 1] == letter;
}

static uint32_t next_char(Build *c) {
    uint32_t code = 0;
    int len = utf8_decode(c->s + c->i, (size_t)(c->n - c->i), &code);
    c->i += len > 0 ? len : 1;
    return code;
}

/* The value of a hexadecimal digit, 99 for anything else. */
static int digit_of(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    char lower = (char)(ch | 32);
    return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : 99;
}

/* Up to max digits, 0 when there is none. */
static uint32_t digits(Build *c, int base, int max) {
    uint32_t v = 0;
    for (int k = 0; k < max && c->i < c->n && digit_of(at(c)) < base; k++)
        v = v * (uint32_t)base + (uint32_t)digit_of(c->s[c->i++]);
    return v;
}

/* Adds the class with this name, as it is written in \p{name}. */
static void named_property(Build *c, const char *name, int len, bool neg) {
    /* in the order of CAT_*, two letters each */
    static const char *const categories =
        "LuLlLtLmLoMnMcMeNdNlNoPcPdPsPePiPfPoSmScSkSoZsZlZpCcCfCsCoCn";
    static const struct {
        const char *name;
        int property;
    } special[] = {
        {"Any", P_ANY},   {"L&", P_CASED},  {"Xan", P_ALNUM},
        {"Xsp", P_SPACE}, {"Xps", P_SPACE}, {"Xwd", P_WORD},
    };
    for (size_t i = 0; i < sizeof special / sizeof *special; i++) {
        if ((int)strlen(special[i].name) == len && !memcmp(special[i].name, name, (size_t)len)) {
            add_property(c, special[i].property, neg);
            return;
        }
    }
    if (len == 1 && *name && strchr("LMNPSZC", *name)) {
        add_property(c, P_MAJOR + *name % 8, neg);      /* see has_property() */
        return;
    }
    if (len == 2) {
        for (int i = 0; i < 30; i++) {
            if (!memcmp(categories + i * 2, name, 2)) {
                add_property(c, P_CAT + i, neg);
                return;
            }
        }
    }
    int script = uni_script(name, (size_t)len);
    if (script < 0)
        fail(c, c->i, "unknown property after \\P or \\p");
    else
        add_property(c, P_SCRIPT + script, neg);
}

/* \p{Name}, \p{^Name}, \pL and their negations with \P; the letter p is still ahead. */
static void property(Build *c) {
    bool neg = c->s[c->i++] == 'P';
    int from = c->i;
    int len = 1;
    if (accept(c, '{')) {
        from = c->i;
        while (c->i < c->n && at(c) != '}')
            c->i++;
        len = c->i - from;
    }
    if (c->i >= c->n) {
        fail(c, c->i, "malformed \\P or \\p sequence");
        return;
    }
    c->i++;
    const char *name = c->s + from;
    if (len > 1 && *name == '^') {
        neg = !neg;
        name++;
        len--;
    }
    named_property(c, name, len, neg);
}

/* An escape that stands for many characters is added to the open set; its letter is ahead. An
 * uppercase letter means all others. False, with nothing consumed, for any other escape. */
static bool class_escape(Build *c) {
    char letter = at(c);
    int p;
    switch (letter) {
    case 'd':
    case 'D':
        p = P_DIGIT;
        break;
    case 'w':
    case 'W':
        p = P_WORD;
        break;
    case 's':
    case 'S':
        p = P_SPACE;
        break;
    case 'h':
    case 'H':
        p = P_HSPACE;
        break;
    case 'v':
    case 'V':
        p = P_VSPACE;
        break;
    case 'p':
    case 'P':
        property(c);
        return true;
    default:
        return false;
    }
    add_property(c, p, !(letter & 32));
    c->i++;
    return true;
}

static uint32_t escaped_control(Build *c, uint32_t code) {
    c->i++;
    return code;
}

/* The character named by an escape; the backslash is already consumed. */
static uint32_t escape(Build *c) {
    const char letter = at(c);
    const int from = c->i;
    switch (letter) {
    case 'n': return escaped_control(c, '\n');
    case 'r': return escaped_control(c, '\r');
    case 't': return escaped_control(c, '\t');
    case 'f': return escaped_control(c, '\f');
    case 'a': return escaped_control(c, 7);
    case 'e': return escaped_control(c, 27);
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
        return digits(c, 8, 3);
    case 'o': {     /* \o{777} */
        c->i++;
        if (!accept(c, '{')) {
            fail(c, c->i, "missing opening brace after \\o");
            return 0;
        }
        uint32_t code = digits(c, 8, 9);
        accept(c, '}');
        return code;
    }
    case 'x': {     /* \xff, \x{10ffff} */
        c->i++;
        if (!accept(c, '{'))
            return digits(c, 16, 2);
        uint32_t code = digits(c, 16, 6);
        accept(c, '}');
        return code;
    }
    case 'c': {     /* \cA: a control character */
        c->i++;
        if (c->i >= c->n) {
            fail(c, c->i, "\\c at end of pattern");
            return 0;
        }
        char key = c->s[c->i++];
        return (uint32_t)(key >= 'a' && key <= 'z' ? key - 32 : key) ^ 64;
    }
    case 'u':
    case 'U':
    case 'l':
    case 'L':
    case 'F':
        fail(c, from + 1, "PCRE2 does not support \\F, \\L, \\l, \\N{name}, \\U, or \\u");
        return 0;
    default:
        break;
    }
    if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z')) {
        fail(c, from, "unrecognized character follows \\");
        return 0;
    }
    return next_char(c);
}

/* [:name:] or [:^name:] inside of brackets. False, with nothing consumed, when what is ahead
 * only starts like that. */
static bool posix_class(Build *c) {
    static const struct {
        const char *name;
        int property;           /* or -1 */
        const char *ranges;     /* then pairs of characters */
    } classes[] = {
        {"alpha", P_ALPHA, ""},
        {"digit", P_DIGIT, ""},
        {"alnum", P_ALNUM, ""},
        {"upper", P_CAT + CAT_LU, ""},
        {"lower", P_CAT + CAT_LL, ""},
        {"space", P_SPACE, ""},
        {"punct", P_PUNCT, ""},
        {"word", P_WORD, ""},
        {"cntrl", P_CAT + CAT_CC, ""},
        {"print", P_PRINT, ""},
        {"graph", P_GRAPH, ""},
        {"blank", P_HSPACE, ""},
        {"xdigit", -1, "09afAF"},
        {"ascii", -1, "\1\177"},
    };
    if (at(c) != '[' || !more(c, 1) || !strchr(":.=", c->s[c->i + 1]))
        return false;
    const int start = c->i;
    const char mark = c->s[start + 1];
    int from = start + 2;
    int end = from;
    while (end < c->n && (c->s[end] == '^' || (c->s[end] >= 'a' && c->s[end] <= 'z')))
        end++;
    if (end + 1 >= c->n || c->s[end] != mark || c->s[end + 1] != ']')
        return false;

    c->i = end + 2;
    if (mark != ':') {
        fail(c, start, "POSIX collating elements are not supported");
        return true;
    }
    bool neg = c->s[from] == '^';
    from += neg;
    for (size_t k = 0; k < sizeof classes / sizeof *classes; k++) {
        size_t len = strlen(classes[k].name);
        if ((int)len != end - from || memcmp(c->s + from, classes[k].name, len))
            continue;
        if (classes[k].property >= 0)
            add_property(c, classes[k].property, neg);
        else if (neg)
            fail(c, start, "this negated class is not supported");
        else {
            for (const char *r = classes[k].ranges; *r; r += 2)
                add_range(c, (unsigned char)r[0], (unsigned char)r[1]);
        }
        return true;
    }
    fail(c, start + 2, "unknown POSIX class name");
    return true;
}

/* One character inside of brackets. False when it was an escape for many, which is then added. */
static bool class_char(Build *c, uint32_t *out) {
    if (at(c) != '\\' || !more(c, 1)) {
        *out = next_char(c);
        return true;
    }
    c->i++;
    if (class_escape(c))
        return false;
    char letter = at(c);
    *out = 0;
    if (letter == 'b') {        /* a backspace here */
        c->i++;
        *out = 8;
    } else if (letter == 'N') {
        fail(c, c->i + 1, "\\N is not supported in a class");
    } else if (letter == 'B' || letter == 'R' || letter == 'X') {
        fail(c, c->i, "escape sequence is invalid in character class");
    } else {
        *out = escape(c);
    }
    return true;
}

/* Whether a "-" is ahead that means a range: one in front of "]" stands for itself. */
static bool at_range(const Build *c) {
    return at(c) == '-' && more(c, 1) && c->s[c->i + 1] != ']';
}

/* "a", "a-z" or an escape for many characters. */
static void class_range(Build *c) {
    uint32_t lo, hi;
    if (!class_char(c, &lo)) {
        if (at_range(c))
            fail(c, c->i, "invalid range in character class");
        return;
    }
    hi = lo;
    if (at_range(c)) {
        c->i++;
        if (!class_char(c, &hi)) {
            fail(c, c->i, "invalid range in character class");
            return;
        }
    }
    if (hi < lo)
        fail(c, c->i - 1, "range out of order in character class");
    else
        add_range(c, lo, hi);
}

/* "[...]" behind its opening bracket. A "]" in the first place stands for itself. */
static void bracket(Build *c) {
    int id = begin_set(c);
    bool neg = accept(c, '^');
    bool quoted = false;        /* between \Q and \E */
    for (bool first = true; !c->err; first = false) {
        if (c->i >= c->n) {
            fail(c, c->n, "missing terminating ] for character class");
            return;
        }
        if (at_escape(c, 'E')) {
            quoted = false;
            c->i += 2;
        } else if (quoted) {
            uint32_t code = next_char(c);
            add_range(c, code, code);
        } else if (!first && accept(c, ']')) {
            break;
        } else if (at_escape(c, 'Q')) {
            quoted = true;
            c->i += 2;
        } else if (!posix_class(c)) {
            class_range(c);
        }
    }
    end_set(c, id, neg);
    emit(c, R_SET, id, 0);
}

/* ---- quantifiers ---- */

/* The number at *i of the pattern, held at 65536. False when there is none. */
static bool read_count(const Build *c, int *i, int *out) {
    int from = *i;
    int v = 0;
    for (; *i < c->n && c->s[*i] >= '0' && c->s[*i] <= '9'; ++*i) {
        v = v * 10 + c->s[*i] - '0';
        if (v > 65536)
            v = 65536;
    }
    *out = v;
    return *i > from;
}

/* {n}, {n,} or {n,m} at c->i; *hi is -1 without an upper bound. False, with nothing consumed,
 * when it is none of them: then the brace stands for itself. */
static bool braces(Build *c, int *lo, int *hi) {
    int i = c->i + 1;
    int last;                   /* the number read last */
    if (!read_count(c, &i, &last))
        return false;
    *lo = *hi = last;
    if (i < c->n && c->s[i] == ',') {
        i++;
        *hi = -1;
        if (i < c->n && c->s[i] != '}') {
            if (!read_count(c, &i, &last))
                return false;
            *hi = last;
        }
    }
    if (i >= c->n || c->s[i] != '}')
        return false;
    if (last > 65535)
        fail(c, i, "number too big in {} quantifier");
    else if (*hi >= 0 && *hi < *lo)
        fail(c, i, "numbers out of order in {} quantifier");
    else
        c->i = i + 1;
    return true;
}

/* Blanks and comments with option x. */
static void skip_space(Build *c) {
    while (c->re->spaced && c->i < c->n) {
        char ch = at(c);
        if (ch == '#') {
            while (c->i < c->n && at(c) != '\n')
                c->i++;
        } else if (ch == ' ' || (ch >= 9 && ch <= 13)) {
            c->i++;
        } else {
            return;
        }
    }
}

/* item{lo,} behind the lo rounds that have to be there:
 *   loop: SPLIT round, end    MARK    item    CHECK    JMP loop    end:
 * A lazy one tries the end first. CHECK leaves the loop after an empty round by stepping over
 * the JMP; without it "(a*)*" would never end. */
static void emit_loop(Build *c, int from, int to, bool lazy) {
    int number = c->re->marks++;
    int loop = emit(c, R_SPLIT, 0, 0);
    emit(c, R_MARK, number, 0);
    copy_ops(c, from, to);
    emit(c, R_CHECK, number, 0);
    emit(c, R_JMP, loop, 0);
    int end = c->re->nop;
    Op *split = &c->re->op[loop];
    split->x = lazy ? end : loop + 1;
    split->y = lazy ? loop + 1 : end;
}

/* count more rounds that may be left out: SPLIT round, end    item    SPLIT round, end ... */
static void emit_optional(Build *c, int from, int to, int count, bool lazy) {
    const int first = c->re->nop;
    for (int i = 0; i < count && !c->err; i++) {
        emit(c, R_SPLIT, -1, 0);        /* the end is known later */
        copy_ops(c, from, to);
    }
    const int end = c->re->nop;
    for (int i = first; i < end; i++) {
        Op *split = &c->re->op[i];
        if (split->k != R_SPLIT || split->x != -1)
            continue;
        split->x = lazy ? end : i + 1;
        split->y = lazy ? i + 1 : end;
    }
}

/* A quantifier behind the item whose operations start at from, if there is one. The item serves
 * as a template: as many copies as needed are put behind it, then it is removed. */
static void quantify(Build *c, int from) {
    Regex *r = c->re;
    skip_space(c);
    if (c->i >= c->n || c->err)
        return;
    int lo, hi;                 /* rounds, hi is -1 for any number of them */
    if (accept(c, '*')) {
        lo = 0;
        hi = -1;
    } else if (accept(c, '+')) {
        lo = 1;
        hi = -1;
    } else if (accept(c, '?')) {
        lo = 0;
        hi = 1;
    } else if (at(c) != '{' || !braces(c, &lo, &hi)) {
        return;
    }
    if (c->err)
        return;
    bool lazy = accept(c, '?');
    bool possessive = !lazy && accept(c, '+');
    if (c->behind && lo != hi) {
        fail(c, c->behind - 1, "lookbehind assertion is not fixed length");
        return;
    }

    const int to = r->nop;
    for (int i = 0; i < lo && !c->err; i++)
        copy_ops(c, from, to);
    if (hi < 0)
        emit_loop(c, from, to, lazy);
    else
        emit_optional(c, from, to, hi - lo, lazy);
    if (c->err)
        return;

    const int len = to - from;
    memmove(r->op + from, r->op + to, sizeof *r->op * (size_t)(r->nop - to));
    r->nop -= len;
    for (int i = from; i < r->nop; i++)
        move_targets(&r->op[i], 0, -len);

    if (possessive) {           /* a*+ is (?>a*) */
        open_gap(c, from);
        emit(c, R_MATCH, 0, 0);
        if (!c->err)
            r->op[from] = (Op){R_ATOM, false, r->nop, 0};
    }
    skip_space(c);
    if (at(c) == '*' || at(c) == '+' || at(c) == '?')
        fail(c, c->i, "quantifier does not follow a repeatable item");
}

/* ---- groups ---- */

static void alternation(Build *c, bool reset);
static void sequence(Build *c);

/* A group name up to and including the closing mark. With define set it names the group that
 * comes next, otherwise it has to be known. Returns the number of the group, 0 on a mistake. */
static int group_name(Build *c, char close, bool define) {
    int from = c->i;
    while (c->i < c->n && at(c) != close)
        c->i++;
    if (c->i >= c->n || c->i == from) {
        fail(c, c->i, "syntax error in subpattern name (missing terminator?)");
        return 0;
    }
    int len = c->i++ - from;
    for (int i = 0; i < c->nnames; i++) {
        const GroupName *known = &c->names[i];
        if (known->len != len || memcmp(c->s + known->at, c->s + from, (size_t)len))
            continue;
        if (define)
            fail(c, c->i - 1,
                 "two named subpatterns have the same name (PCRE2_DUPNAMES not set)");
        return known->group;
    }
    if (!define) {
        fail(c, from, "reference to non-existent subpattern");
        return 0;
    }
    if (c->nnames == 64) {
        fail(c, from, "too many named subpatterns");
        return 0;
    }
    int group = c->re->groups + 1;
    c->names[c->nnames++] = (GroupName){from, len, group};
    return group;
}

/* Remembers a reference to a group that may still follow, for the check at the end. */
static void note_reference(Build *c, int group, int from) {
    if (group <= c->max_ref)
        return;
    c->max_ref = group;
    c->ref_at = from;
}

static void back_reference(Build *c, int group, int from) {
    note_reference(c, group, from);
    emit(c, R_BACK, group, 0);
}

static void capture(Build *c) {
    int group = ++c->re->groups;
    emit(c, R_SAVE, group * 2, 0);
    alternation(c, false);
    emit(c, R_SAVE, group * 2 + 1, 0);
}

/* What a lookaround or an atomic group contains. start is the offset of its parenthesis. */
static void nested(Build *c, OpKind kind, bool neg, int start) {
    int head = emit(c, kind, 0, 0);
    int outer = c->behind;
    c->behind = kind == R_BEHIND ? start + 1 : 0;
    alternation(c, false);
    c->behind = outer;
    emit(c, R_MATCH, 0, 0);
    if (c->err)
        return;
    c->re->op[head].x = c->re->nop;
    c->re->op[head].neg = neg;
}

/* "(?(1)yes|no)" or "(?(<name>)yes|no)", behind "(?(". */
static void conditional(Build *c) {
    Regex *r = c->re;
    int group = 0;
    if (at(c) >= '0' && at(c) <= '9') {
        group = (int)digits(c, 10, 5);
        if (!accept(c, ')'))
            fail(c, c->i, "missing closing parenthesis for condition");
    } else if (accept(c, '<')) {
        group = group_name(c, '>', false);
        accept(c, ')');
    } else {
        fail(c, c->i, "this kind of condition is not supported");
        return;
    }
    note_reference(c, group, c->i);

    int cond = emit(c, R_COND, 0, group);
    sequence(c);
    int skip = emit(c, R_JMP, 0, 0);
    if (c->err)
        return;
    r->op[cond].x = r->nop;
    if (accept(c, '|'))
        sequence(c);
    if (at(c) == '|')
        fail(c, c->i, "conditional subpattern contains more than two branches");
    if (!c->err)
        r->op[skip].x = r->nop;
}

/* The letters of "(?i-m:...)" or "(?i-m)" up to the ":" or ")". False on a mistake. */
static bool read_options(Build *c) {
    Regex *r = c->re;
    bool on = true;
    for (; c->i < c->n && at(c) != ':' && at(c) != ')'; c->i++) {
        switch (at(c)) {
        case '-':
            on = false;
            break;
        case 'i':
            r->icase = on;
            break;
        case 'm':
            r->multi = on;
            break;
        case 's':
            r->dotall = on;
            break;
        case 'x':
            r->spaced = on;
            break;
        default:
            fail(c, c->i, "unrecognized character after (? or (?-");
            return false;
        }
    }
    return true;
}

/* "(" and what belongs to it. False when nothing stands there that could be repeated: after a
 * comment, a change of options or a mistake. */
static bool group(Build *c) {
    Regex *r = c->re;
    const int start = c->i++;
    const bool icase = r->icase, multi = r->multi, dotall = r->dotall, spaced = r->spaced;
    if (!accept(c, '?')) {
        capture(c);
    } else {
        const char kind = at(c);
        const char second = more(c, 1) ? c->s[c->i + 1] : 0;
        if (kind == '=' || kind == '!') {
            c->i++;
            nested(c, R_LOOK, kind == '!', start);
        } else if (kind == '>') {
            c->i++;
            nested(c, R_ATOM, false, start);
        } else if (kind == '<' && (second == '=' || second == '!')) {
            c->i += 2;
            nested(c, R_BEHIND, second == '!', start);
        } else if (kind == '#') {
            while (c->i < c->n && at(c) != ')')
                c->i++;
            if (c->i++ >= c->n)
                fail(c, c->n, "missing ) after (?# comment");
            return false;
        } else if (kind == '|') {           /* every alternative numbers its groups alike */
            c->i++;
            alternation(c, true);
        } else if (kind == '(') {
            c->i++;
            conditional(c);
        } else if (kind == 'P' && second == '=') {
            c->i += 2;
            int from = c->i;
            back_reference(c, group_name(c, ')', false), from);
            return true;                    /* the name took the parenthesis along */
        } else if (kind == 'R' || (kind >= '0' && kind <= '9')) {
            accept(c, 'R');
            int called = (int)digits(c, 10, 5);
            note_reference(c, called, c->i);
            emit(c, R_CALL, called, 0);
        } else if (kind == '<' || kind == '\'' || (kind == 'P' && second == '<')) {
            c->i += kind == 'P' ? 2 : 1;
            group_name(c, kind == '\'' ? '\'' : '>', true);
            if (!c->err)
                capture(c);
        } else {
            if (!read_options(c))
                return false;
            if (accept(c, ')'))             /* they apply to the rest of the group around it */
                return false;
            c->i++;
            alternation(c, false);
        }
    }
    r->icase = icase;
    r->multi = multi;
    r->dotall = dotall;
    r->spaced = spaced;
    if (c->err)
        return false;
    if (!accept(c, ')')) {
        fail(c, c->n, "missing closing parenthesis");
        return false;
    }
    return true;
}

/* ---- sequences ---- */

/* \R: ATOM( SPLIT crlf, other    crlf: '\r' '\n' JMP end    other: SET    end: MATCH ) */
static void line_break(Build *c) {
    int atom = emit(c, R_ATOM, 0, 0);
    int split = emit(c, R_SPLIT, 0, 0);
    emit(c, R_CHAR, '\r', 0);
    emit(c, R_CHAR, '\n', 0);
    int jump = emit(c, R_JMP, 0, 0);
    int id = begin_set(c);
    add_property(c, P_VSPACE, false);
    end_set(c, id, false);
    int other = emit(c, R_SET, id, 0);
    int end = emit(c, R_MATCH, 0, 0);
    if (c->err)
        return;
    Op *op = c->re->op;
    op[split].x = split + 1;
    op[split].y = other;
    op[jump].x = end;
    op[atom].x = end + 1;
}

/* The operation of an escape that tests the place, -1 for other letters. */
static int place_escape(char letter) {
    switch (letter) {
    case 'b': return R_WORD;
    case 'B': return R_NWORD;
    case 'A': return R_BOT;
    case 'z': return R_EOT;
    case 'Z': return R_EOTN;
    case 'G': return R_START;
    case 'K': return R_KEEP;
    default: return -1;
    }
}

/* \k<name>, \k{name} or \k'name', the k is ahead and start the offset of the backslash. */
static void named_reference(Build *c, int start) {
    char open = more(c, 1) ? c->s[c->i + 1] : 0;
    c->i += 2;
    if (open != '<' && open != '{' && open != '\'') {
        fail(c, start + 2, "\\k is not followed by a braced, angle-bracketed, or quoted name");
        return;
    }
    char close = open == '<' ? '>' : open == '{' ? '}' : open;
    back_reference(c, group_name(c, close, false), start);
}

/* \g1, \g{1}, \g{-1} or \g{name}, behind the g. A negative number counts back from here. */
static void general_reference(Build *c, int start) {
    bool braced = accept(c, '{');
    bool back = accept(c, '-');
    if (digit_of(at(c)) < 10) {
        int group = (int)digits(c, 10, 5);
        if (back)
            group = c->re->groups + 1 - group;
        if (braced)
            accept(c, '}');
        if (group <= 0)
            fail(c, start + 2, "reference to non-existent subpattern");
        back_reference(c, group, start + 1);
    } else if (braced) {
        back_reference(c, group_name(c, '}', false), start + 1);
    } else {
        fail(c, c->i, "a numbered reference must not be zero");
    }
}

/* An escape outside of brackets, at its backslash. False when nothing stands there that could
 * be repeated. */
static bool escape_item(Build *c) {
    Regex *r = c->re;
    const int start = c->i++;
    if (c->i >= c->n) {
        fail(c, c->i, "\\ at end of pattern");
        return false;
    }
    const char letter = at(c);
    int place = place_escape(letter);
    if (place >= 0) {
        c->i++;
        emit(c, (OpKind)place, 0, 0);
        return false;
    }
    switch (letter) {
    case 'Q': {
        c->i++;
        const char *end = strstr(c->s + c->i, "\\E");
        c->quoted = end ? (int)(end - c->s) : c->n;
        return false;
    }
    case 'E':
        c->i++;
        return false;
    case 'N':
        c->i++;
        emit(c, R_ANY, 0, 0);
        return true;
    case 'C':
        c->i++;
        emit(c, R_ALL, 0, 0);
        return true;
    case 'X':
        c->i++;
        emit(c, R_CLUSTER, 0, 0);
        return true;
    case 'R':
        c->i++;
        line_break(c);
        return true;
    case 'k':
        named_reference(c, start);
        return true;
    case 'g':
        c->i++;
        general_reference(c, start);
        return true;
    default:
        break;
    }
    if (letter >= '1' && letter <= '9') {
        /* a group, or an octal character when there are not that many groups yet */
        int number = (int)digits(c, 10, 5);
        if (number < 10 || letter >= '8' || number <= r->groups) {
            back_reference(c, number, c->i - 1);
            return true;
        }
        c->i = start + 1;
    }
    int id = begin_set(c);
    if (class_escape(c)) {
        end_set(c, id, false);
        emit(c, R_SET, id, 0);
    } else {
        r->nset--;              /* the set was not needed */
        emit(c, R_CHAR, (int)escape(c), 0);
    }
    return true;
}

/* One item of a sequence without its quantifier. False when there is nothing to repeat. */
static bool item(Build *c) {
    Regex *r = c->re;
    switch (at(c)) {
    case '^':
        c->i++;
        emit(c, r->multi ? R_BOL : R_BOT, 0, 0);
        return false;
    case '$':
        c->i++;
        emit(c, r->multi ? R_EOL : R_EOTN, 0, 0);
        return false;
    case '.':
        c->i++;
        emit(c, r->dotall ? R_ALL : R_ANY, 0, 0);
        return true;
    case '[':
        c->i++;
        bracket(c);
        return true;
    case '*':
    case '+':
    case '?':
        fail(c, c->i, "quantifier does not follow a repeatable item");
        return false;
    case '(':
        return group(c);
    case '\\':
        return escape_item(c);
    default:
        emit(c, R_CHAR, (int)next_char(c), 0);
        return true;
    }
}

/* Marks what compares characters from an operation on, see OpKind. */
static void ignore_case(Regex *r, int from) {
    for (int i = from; i < r->nop; i++) {
        if (r->op[i].k == R_CHAR || r->op[i].k == R_SET || r->op[i].k == R_BACK)
            r->op[i].y = 1;
    }
}

/* An item with its quantifier, or one character of a \Q...\E stretch. */
static void quantified_item(Build *c) {
    const int start = c->i;
    const int from = c->re->nop;
    if (c->i < c->quoted)
        emit(c, R_CHAR, (int)next_char(c), 0);
    else if (!item(c))
        return;
    if (c->re->icase && !c->err)
        ignore_case(c->re, from);
    if (c->i < c->quoted)
        return;
    if (start < c->quoted && at(c) == '\\')
        c->i += 2;              /* the \E; a quantifier behind it is for the last character */
    if (!c->err)
        quantify(c, from);
}

static void sequence(Build *c) {
    while (!c->err && c->i < c->n) {
        /* Inside \Q...\E even whitespace, | and ) are literal characters. */
        if (c->i >= c->quoted) {
            skip_space(c);
            if (c->i == c->n || at(c) == '|' || at(c) == ')')
                return;
        }
        quantified_item(c);
    }
}

/* first|second|third:
 *   SPLIT a, b    a: first JMP end    b: SPLIT c, d    c: second JMP end    d: third    end:
 * reset: every alternative counts its groups from the same number. */
static void alternation(Build *c, bool reset) {
    Regex *r = c->re;
    if (++c->depth > 200) {
        fail(c, c->i, "parentheses are too deeply nested");
        return;
    }
    const int start = r->nop;
    const int base = r->groups;
    int from = start;           /* the alternative being read */
    int most = base;
    for (;;) {
        sequence(c);
        if (r->groups > most)
            most = r->groups;
        if (c->err || !accept(c, '|'))
            break;
        if (reset)
            r->groups = base;
        open_gap(c, from);
        emit(c, R_JMP, -1, 0);      /* the end is known later */
        if (c->err)
            break;
        r->op[from] = (Op){R_SPLIT, false, from + 1, r->nop};
        from = r->nop;
    }
    r->groups = most;
    if (from != start && !c->err) {
        for (int i = start; i < r->nop; i++) {
            if (r->op[i].k == R_JMP && r->op[i].x == -1)
                r->op[i].x = r->nop;
        }
    }
    c->depth--;
}

/* ---- properties of characters ---- */

/* p is the member lo of a Range with PROP set. */
static bool has_property(uint32_t p, uint32_t ch) {
    const bool neg = p & PROP_NOT;
    const int k = (int)(p & 0xFFFFFF);
    if (k >= P_SCRIPT)
        return uni_in_script(ch, k - P_SCRIPT) != neg;
    const int cat = uni_cat(ch);
    if (k < P_MAJOR)
        return (cat == k) != neg;
    if (k < P_WORD) {
        /* the first letters in the order of CAT_*, told apart by their value modulo 8 */
        static const char major[] = "LLLLLMMMNNNPPPPPPPSSSSZZZCCCCC";
        return (major[cat] % 8 == k - P_MAJOR) != neg;
    }
    const bool letter = cat <= CAT_LO;
    const bool number = cat >= CAT_ND && cat <= CAT_NO;
    const bool blank = cat == CAT_ZS || ch == 9 || ch == 0x180E;
    const bool line = (ch >= 10 && ch <= 13) || ch == 0x85 || ch == 0x2028 || ch == 0x2029;
    const bool ink = cat < CAT_ZS || (cat == CAT_CF && ch != 0x61C && ch != 0x180E &&
                                      (ch < 0x2066 || ch > 0x2069));
    bool has;
    switch (k) {
    case P_WORD:
        has = letter || number || ch == '_';
        break;
    case P_SPACE:
        has = blank || line;
        break;
    case P_DIGIT:
        has = cat == CAT_ND;
        break;
    case P_ALPHA:
        has = letter;
        break;
    case P_ALNUM:
        has = letter || number;
        break;
    case P_PUNCT:
        has = (cat >= CAT_PC && cat <= CAT_PO) || (ch < 128 && cat >= CAT_SM && cat <= CAT_SO);
        break;
    case P_GRAPH:
        has = ink;
        break;
    case P_PRINT:
        has = ink || cat == CAT_ZS;
        break;
    case P_CASED:
        has = cat <= CAT_LT;
        break;
    case P_HSPACE:
        has = blank;
        break;
    case P_VSPACE:
        has = line;
        break;
    default:
        has = true;
        break;
    }
    return has != neg;
}

/* With any_case the other cases of the character are tried as well: uni_next_case() goes round
 * in a circle. */
static bool in_set(const Regex *r, int id, uint32_t ch, bool any_case) {
    const Set *s = &r->set[id];
    for (int i = 0; i < s->n; i++) {
        Range range = r->range[s->at + i];
        if (range.lo & PROP) {
            if (has_property(range.lo, ch))
                return !s->neg;
            continue;
        }
        uint32_t x = ch;
        do {
            if (x >= range.lo && x <= range.hi)
                return !s->neg;
            x = any_case ? uni_next_case(x) : ch;
        } while (x != ch);
    }
    return s->neg;
}

static bool same_char(uint32_t a, uint32_t b, bool any_case) {
    if (a == b)
        return true;
    if (any_case) {
        for (uint32_t x = uni_next_case(a); x != a; x = uni_next_case(x)) {
            if (x == b)
                return true;
        }
    }
    return false;
}

/* Whether the offset lies inside of a character. */
static bool is_inside_char(const char *s, int n, int i) {
    return i > 0 && i < n && ((unsigned char)s[i] & 0xC0) == 0x80;
}

/* Whether the character that covers the offset is one of \w. */
static bool is_word_at(const char *s, int n, int i) {
    if (i < 0 || i >= n)
        return false;
    while (is_inside_char(s, n, i))
        i--;
    uint32_t ch;
    utf8_decode(s + i, (size_t)(n - i), &ch);
    return has_property(PROP | P_WORD, ch);
}

/* ---- matching ---- */

/* An entry of the backtracking stack: an alternative to try at pc and i, or, with pc < 0, the
 * value a slot had before it was written. */
typedef struct Backtrack {
    int pc, i;
    int slot, old;
} Backtrack;

/* State of one search. Slots are offsets into the text or -1, in three parts:
 *   2 * (groups + 1)   start and end of the match and of every group
 *   marks              where the current round of a loop started
 *   groups + 1         start of a group whose end is not reached yet */
typedef struct Matcher {
    VM *vm;
    Regex *re;
    const char *s;
    int n, start;               /* length of the text, where the search began */
    int *slots;
    Backtrack *stack;
    size_t depth, cap;
    uint64_t steps;
    bool gave_up;               /* a limit was reached: the result says nothing */
} Matcher;

static int slot_count(const Regex *r) {
    return (r->groups + 1) * 3 + r->marks;
}

static int mark_slot(const Regex *r, int loop) {
    return (r->groups + 1) * 2 + loop;
}

static int open_slot(const Regex *r, int group) {
    return (r->groups + 1) * 2 + r->marks + group;
}

static void push_backtrack(Matcher *m, Backtrack b) {
    if (m->depth == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 256;
        m->stack = mem_realloc(&m->vm->mem, m->stack, sizeof *m->stack * m->cap);
        mem_scratch(&m->vm->mem, m->stack);
    }
    m->stack[m->depth++] = b;
}

/* Writes a slot so that backtracking undoes it. */
static void set_slot(Matcher *m, int slot, int value) {
    push_backtrack(m, (Backtrack){-1, 0, slot, m->slots[slot]});
    m->slots[slot] = value;
}

/* The end of \X at i: one character, "\r\n" together, then all marks and joiners. */
static int cluster_end(const Matcher *m, int i) {
    uint32_t ch;
    i += utf8_decode(m->s + i, (size_t)(m->n - i), &ch);
    if (ch == '\r' && i < m->n && m->s[i] == '\n')
        i++;
    while (i < m->n) {
        int len = utf8_decode(m->s + i, (size_t)(m->n - i), &ch);
        int cat = uni_cat(ch);
        if ((cat < CAT_MN || cat > CAT_ME) && ch != 0x200D)
            break;
        i += len;
    }
    return i;
}

/* The end of the text of a group when it stands at i once more, otherwise -1. */
static int back_reference_end(const Matcher *m, int group, int i, bool any_case) {
    if (group > m->re->groups)
        return -1;
    int from = m->slots[group * 2];
    const int to = m->slots[group * 2 + 1];
    if (from < 0 || to < 0)
        return -1;
    while (from < to) {
        uint32_t wanted, ch;
        if (i >= m->n)
            return -1;
        from += utf8_decode(m->s + from, (size_t)(to - from), &wanted);
        i += utf8_decode(m->s + i, (size_t)(m->n - i), &ch);
        if (!same_char(wanted, ch, any_case))
            return -1;
    }
    return i;
}

static int match_from(Matcher *m, int pc, int i, int need, int stop, int depth);

/* Runs a group once more at i, like a subroutine: afterwards all slots have their old values,
 * and its alternatives are forgotten. Returns the end or -1. */
static int call_group(Matcher *m, int group, int i, int depth) {
    Regex *r = m->re;
    int pc = 0;
    int stop = -1;
    if (group) {
        while (pc < r->nop && !(r->op[pc].k == R_SAVE && r->op[pc].x == group * 2))
            pc++;
        pc++;
        stop = group * 2 + 1;
    }
    const size_t size = sizeof *m->slots * (size_t)slot_count(r);
    const size_t base = m->depth;
    int *old = mem_alloc(&m->vm->mem, size);
    memcpy(old, m->slots, size);
    int end = match_from(m, pc, i, -1, stop, depth);
    memcpy(m->slots, old, size);
    mem_free(&m->vm->mem, old);
    m->depth = base;
    return end;
}

/* Runs the operations from pc on at the offset i. Returns the offset where they end or -1.
 *
 * An operation that fails goes back to the newest entry of the stack; when none is left that
 * was pushed by this run, the run has failed and all slots have their old values. After a
 * success the entries for slots stay, so that an outer run can still undo them, while the
 * alternatives are dropped: that is what makes nested parts atomic. The outermost run needs
 * neither any more.
 *
 * need >= 0 asks for that exact end, for a lookbehind. stop is the slot whose saving ends the
 * run of a called group, else -1. Check m->gave_up behind every nested run. */
static int match_from(Matcher *m, int pc, int i, int need, int stop, int depth) {
    const size_t base = m->depth;
    Regex *r = m->re;
    if (depth > 200) {
        m->gave_up = true;
        return -1;
    }
    for (;;) {
        if (++m->steps > 200000000u) {
            m->gave_up = true;
            return -1;
        }
        const Op *o = &r->op[pc];
        bool ok = true;
        bool done = false;
        switch (o->k) {
        case R_CHAR:
        case R_ANY:
        case R_ALL:
        case R_SET: {
            if (i >= m->n) {
                ok = false;
                break;
            }
            uint32_t ch;
            int len = utf8_decode(m->s + i, (size_t)(m->n - i), &ch);
            if (o->k == R_CHAR)
                ok = same_char(ch, (uint32_t)o->x, o->y);
            else if (o->k == R_ANY)
                ok = ch != '\n';
            else if (o->k == R_SET)
                ok = in_set(r, o->x, ch, o->y);
            if (ok) {
                i += len;
                pc++;
            }
            break;
        }
        case R_CLUSTER:
            if (i >= m->n) {
                ok = false;
                break;
            }
            i = cluster_end(m, i);
            pc++;
            break;

        case R_SPLIT:
            push_backtrack(m, (Backtrack){o->y, i, 0, 0});
            pc = o->x;
            break;
        case R_JMP:
            pc = o->x;
            break;
        case R_MARK:
            set_slot(m, mark_slot(r, o->x), i);
            pc++;
            break;
        case R_CHECK:           /* an empty round ends the loop, see emit_loop() */
            pc += m->slots[mark_slot(r, o->x)] == i ? 2 : 1;
            break;
        case R_COND:
            pc = m->slots[o->y * 2 + 1] >= 0 ? pc + 1 : o->x;
            break;

        case R_SAVE: {
            /* a group has its old value until its end is reached */
            const int open = open_slot(r, o->x / 2);
            if (o->x == stop) {
                done = true;
                break;
            }
            if (o->x & 1) {
                set_slot(m, o->x - 1, m->slots[open]);
                set_slot(m, o->x, i);
            } else {
                set_slot(m, open, i);
            }
            pc++;
            break;
        }
        case R_KEEP:
            set_slot(m, 0, i);
            pc++;
            break;

        case R_BOT:
            ok = i == 0;
            pc++;
            break;
        case R_START:
            ok = i == m->start;
            pc++;
            break;
        case R_EOT:
            ok = i == m->n;
            pc++;
            break;
        case R_EOTN:
            ok = i == m->n || (i == m->n - 1 && m->s[i] == '\n');
            pc++;
            break;
        case R_BOL:
            ok = i == 0 || (m->s[i - 1] == '\n' && i < m->n);
            pc++;
            break;
        case R_EOL:
            ok = i == m->n || m->s[i] == '\n';
            pc++;
            break;
        case R_WORD:
        case R_NWORD: {
            bool border = is_word_at(m->s, m->n, i - 1) != is_word_at(m->s, m->n, i);
            ok = border == (o->k == R_WORD);
            pc++;
            break;
        }

        case R_BACK:
            i = back_reference_end(m, o->x, i, o->y);
            ok = i >= 0;
            pc++;
            break;
        case R_CALL:
            i = call_group(m, o->x, i, depth + 1);
            if (m->gave_up)
                return -1;
            ok = i >= 0;
            pc++;
            break;
        case R_LOOK:
        case R_ATOM: {
            int end = match_from(m, pc + 1, i, -1, -1, depth + 1);
            if (m->gave_up)
                return -1;
            ok = (end >= 0) != o->neg;
            if (o->k == R_ATOM)
                i = end;
            pc = o->x;
            break;
        }
        case R_BEHIND: {
            /* tried from every place in front of i, the nearest first */
            bool found = false;
            for (int from = i; from >= 0 && !found; from--) {
                if (is_inside_char(m->s, m->n, from))
                    continue;
                found = match_from(m, pc + 1, from, i, -1, depth + 1) >= 0;
                if (m->gave_up)
                    return -1;
            }
            ok = found != o->neg;
            pc = o->x;
            break;
        }

        case R_MATCH:
            if (need >= 0 && i != need)
                ok = false;
            else
                done = true;
            break;
        default:                /* R_FAIL */
            ok = false;
            break;
        }

        if (done) {
            size_t kept = base;
            for (size_t k = base; k < m->depth; k++) {
                if (m->stack[k].pc < 0)
                    m->stack[kept++] = m->stack[k];
            }
            m->depth = kept;
            return i;
        }
        while (!ok) {
            if (m->depth == base)
                return -1;
            Backtrack b = m->stack[--m->depth];
            if (b.pc < 0) {
                m->slots[b.slot] = b.old;
            } else {
                pc = b.pc;
                i = b.i;
                ok = true;
            }
        }
    }
}

/* ---- a needed character ---- */

/* Whether the end can be reached without the operation at skip. seen and todo have room for a
 * flag and for two targets of every operation. */
static bool avoidable(const Regex *r, int skip, char *seen, int *todo) {
    int n = 0;
    memset(seen, 0, (size_t)r->nop);
    todo[n++] = 0;
    while (n) {
        int pc = todo[--n];
        if (pc == skip || pc >= r->nop || seen[pc])
            continue;
        seen[pc] = 1;
        const Op *o = &r->op[pc];
        switch (o->k) {
        case R_MATCH:
            return true;
        case R_FAIL:
            break;
        case R_SPLIT:
            todo[n++] = o->y;
            todo[n++] = o->x;
            break;
        case R_COND:
            todo[n++] = o->x;
            todo[n++] = pc + 1;
            break;
        case R_CHECK:
            todo[n++] = pc + 2;
            todo[n++] = pc + 1;
            break;
        case R_JMP:
        case R_LOOK:            /* what is nested in them does not count as needed */
        case R_BEHIND:
        case R_ATOM:
            todo[n++] = o->x;
            break;
        default:
            todo[n++] = pc + 1;
            break;
        }
    }
    return false;
}

/* The last plain character no match can do without, 0 when there is none among the last few.
 * Texts that lack it are turned down at once, and no match starts behind its last place. */
static int find_needed(VM *vm, const Regex *r) {
    char *seen = mem_alloc(&vm->mem, (size_t)r->nop + 1);
    int *todo = mem_alloc(&vm->mem, sizeof *todo * ((size_t)r->nop * 2 + 2));
    int found = 0;
    for (int i = r->nop - 1, tries = 16; i >= 0 && tries && !found; i--) {
        const Op *o = &r->op[i];
        if (o->k != R_CHAR || o->x <= 0 || o->x > 127)
            continue;
        if (o->y && (o->x | 32) >= 'a' && (o->x | 32) <= 'z')       /* in any case */
            continue;
        tries--;
        if (!avoidable(r, i, seen, todo))
            found = o->x;
    }
    mem_free(&vm->mem, seen);
    mem_free(&vm->mem, todo);
    return found;
}

/* ---- functions of the VM ---- */

/* The stored form of a compiled expression. */
static Value store_program(VM *vm, const Regex *re) {
    const Layout size = layout_of(re);
    BytesO *b = bytes_new(vm, (int)(sizeof *re + size.ops + size.ranges + size.sets));
    uint8_t *to = b->b;
    memcpy(to, re, sizeof *re);
    to += sizeof *re;
    if (size.ops)
        memcpy(to, re->op, size.ops);
    to += size.ops;
    if (size.ranges)
        memcpy(to, re->range, size.ranges);
    to += size.ranges;
    if (size.sets)
        memcpy(to, re->set, size.sets);
    b->regex = true;
    return OBJV(b);
}

/* The counts and options of a stored expression. Its pointers are stale. */
static Regex load_header(const BytesO *b) {
    Regex re;
    memcpy(&re, b->b, sizeof re);
    return re;
}

/* All of it, in blocks that free_program() gives back. They are marked as temporary, since a
 * failed allocation leaves by longjmp. */
static Regex load_program(VM *vm, const BytesO *b) {
    Regex re = load_header(b);
    const Layout size = layout_of(&re);
    const uint8_t *from = b->b + sizeof re;
    re.op = mem_temp(&vm->mem, size.ops + 1);
    re.range = mem_temp(&vm->mem, size.ranges + 1);
    re.set = mem_temp(&vm->mem, size.sets + 1);
    memcpy(re.op, from, size.ops);
    memcpy(re.range, from + size.ops, size.ranges);
    memcpy(re.set, from + size.ops + size.ranges, size.sets);
    return re;
}

static void free_program(VM *vm, Regex *re) {
    mem_free(&vm->mem, re->op);
    mem_free(&vm->mem, re->range);
    mem_free(&vm->mem, re->set);
}

/* compile(pattern, options) */
FN(re_new) {
    UNUSED;
    if (!is_obj(a[0], O_STR) || !is_obj(a[1], O_STR))
        return vm_throw(vm, "Null Access");
    Regex re = {0};
    for (const char *option = AS(Str, a[1])->s; *option; option++) {
        switch (*option) {
        case 'i':
            re.icase = true;
            break;
        case 'm':
            re.multi = true;
            break;
        case 's':
            re.dotall = true;
            break;
        case 'g':
            re.global = true;
            break;
        case 'u':
            break;
        default:
            return vm_throw(vm, "Unsupported regexp option '%c'", *option);
        }
    }
    const Str *pattern = AS(Str, a[0]);
    Build c = {.vm = vm, .re = &re, .s = pattern->s, .n = (int)pattern->len};
    alternation(&c, false);
    if (!c.err && c.i < c.n)
        fail(&c, c.i, "unmatched closing parenthesis");
    if (c.max_ref > re.groups)
        fail(&c, c.ref_at, "reference to non-existent subpattern");
    if (!c.err)
        emit(&c, R_MATCH, 0, 0);
    if (!c.err) {
        re.must = find_needed(vm, &re);
        *ret = store_program(vm, &re);
    }
    free_program(vm, &re);
    return c.err ? vm_throw(vm, "at %d: %s", c.err_at, c.err) : true;
}

/* isGlobal(regex) */
FN(re_global) {
    UNUSED;
    NEED_REGEX(0);
    *ret = BOOLV(load_header(REGEX_BYTES(0)).global);
    return true;
}

/* checkReplacement(regex, by): checks references before matching, even when there will be no
 * match. A numeric zero in eval's replacement syntax expands to argv[0], which is returned for
 * a replacement that has one. */
FN(re_template) {
    UNUSED;
    NEED_REGEX(0);
    if (!is_obj(a[1], O_STR))
        return vm_throw(vm, "Null Access");
    const Regex re = load_header(REGEX_BYTES(0));
    const unsigned groups = (unsigned)re.groups;
    const Str *by = AS(Str, a[1]);
    bool zero = false;
    for (size_t i = 0; i + 1 < by->len; i++) {
        if (by->s[i] != '$')
            continue;
        char ch = by->s[++i];
        if (ch == '+' && !groups)
            return vm_eval_error(vm, re.global
                                         ? "Error: Pcre2.replace: no backreferences"
                                         : "Error: Pcre2.replace_first: no backreferences");
        if (ch < '0' || ch > '9')
            continue;
        unsigned group = 0;
        for (;;) {
            unsigned digit = (unsigned)(by->s[i] - '0');
            if (group > groups / 10 || group * 10 + digit > groups)
                return vm_eval_error(
                    vm, re.global ? "Error: Pcre2.replace: backreference denotes nonexistent "
                                    "subpattern"
                                  : "Error: Pcre2.replace_first: backreference denotes "
                                    "nonexistent subpattern");
            group = group * 10 + digit;
            if (i + 1 == by->len || by->s[i + 1] < '0' || by->s[i + 1] > '9')
                break;
            i++;
        }
        if (!group)
            zero = true;
    }
    const char *name = vm->invocation ? vm->invocation : vm->pr.file;
    *ret = zero && name ? OBJV(str_new(vm, name, strlen(name))) : NULLV;
    return true;
}

/* An omitted or odd argument counts as 0. */
static int index_of(Value v) {
    return v.t == V_INT ? v.u.i : 0;
}

/* The first match that starts at m->start or behind it. Returns its end or -1, *from receives
 * its start. */
static int search(Matcher *m, int *from) {
    const char *text = m->s;
    const int start = m->start;
    const char must = (char)m->re->must;
    const int nslots = slot_count(m->re);
    int last = m->n;            /* no match starts behind this */
    if (must) {
        do
            last--;
        while (last >= start && text[last] != must);
    }
    for (int i = start; i <= last; i++) {
        if (i != start && is_inside_char(text, m->n, i))
            continue;
        for (int k = 0; k < nslots; k++)
            m->slots[k] = -1;
        m->depth = 0;
        int end = match_from(m, 0, i, -1, -1, 0);
        if (end >= 0 || m->gave_up) {
            *from = i;
            return end;
        }
    }
    return -1;
}

/* exec(regex, text, from, length): start and end of the match and of every group, -1 for those
 * that took no part, or null. A negative length goes up to the end of the text.
 * Offsets into the text are bytes. Starting a search in the middle of a character is possible
 * after a zero-width match or via matchSub. */
FN(re_exec) {
    UNUSED;
    NEED_REGEX(0);
    if (!is_obj(a[1], O_STR))
        return vm_throw(vm, "Null Access");
    const Str *text = AS(Str, a[1]);
    const int from = index_of(a[2]);
    const int length = index_of(a[3]);
    const int64_t stop = length < 0 ? (int64_t)text->len : (int64_t)from + length;
    if (stop < 0)
        return vm_eval_error(vm, "Invalid_argument(\"String.sub / Bytes.sub\")");
    if ((uint64_t)stop > text->len) {
        *ret = NULLV;
        return true;
    }
    if (from < 0 || from > stop)
        return vm_eval_error(vm,
                             "Invalid_argument(\"Pcre2.pcre2_match_stub: illegal position\")");

    Regex re = load_program(vm, REGEX_BYTES(0));
    Matcher m = {.vm = vm, .re = &re, .s = text->s, .n = (int)stop, .start = from};
    m.slots = mem_temp(&vm->mem, sizeof *m.slots * (size_t)slot_count(&re));
    int start = 0;
    int end = search(&m, &start);
    if (end >= 0) {
        if (m.slots[0] < 0)     /* unless \K has set it */
            m.slots[0] = start;
        m.slots[1] = end;
        const int count = (re.groups + 1) * 2;
        Arr *offsets = arr_new(vm, count);
        for (int i = 0; i < count; i++) {
            bool took_part = m.slots[i & ~1] >= 0 && m.slots[i | 1] >= 0;
            arr_push(vm, offsets, INTV(took_part ? m.slots[i] : -1));
        }
        *ret = OBJV(offsets);
    }
    free_program(vm, &re);
    mem_free(&vm->mem, m.slots);
    mem_free(&vm->mem, m.stack);
    return m.gave_up ? vm_throw(vm, "Regular expression is too complex") : true;
}
