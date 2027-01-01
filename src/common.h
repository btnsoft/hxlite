/* Shared infrastructure of the compiler and the machine:
 * tracked memory, arenas, string buffers, atoms, UTF-8, source files and diagnostics.
 *
 * Two kinds of failure leave by longjmp. A failed allocation goes to Mem.oom, a mistake in the
 * program goes to the innermost ErrFrame of the Core. */
#ifndef HXL_COMMON_H
#define HXL_COMMON_H

#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "errors.h"

/* ---- memory ---- every block belongs to one VM and is released with it. */

/* Failures unwind synchronously. Darwin's setjmp also saves the signal mask and the alternate
 * stack, which costs system calls, and its longjmp gives the mask of this thread to all the
 * others. Leave them to the host. */
#if defined(__APPLE__) && !defined(_ANSI_SOURCE) && !defined(HXL_NO_OS)
typedef sigjmp_buf MemJump;
#define mem_setjmp(env) sigsetjmp(env, 0)
#define mem_longjmp(env) siglongjmp(env, 1)
#else
typedef jmp_buf MemJump;
#define mem_setjmp(env) setjmp(env)
#define mem_longjmp(env) longjmp(env, 1)
#endif

/* Stands in front of ordinary blocks. Live blocks form a ring through Mem.head, idle ones a
 * list through next. The GC tracks its own blocks while live, see mem_take_object. */
typedef struct MemHdr {
    struct MemHdr *prev, *next;
    size_t size;      /* bytes that were asked for, without this header */
    size_t scratch;   /* 0, or 1 + the level of the call that alone needs this block */
} MemHdr;

/* On Linux the allocator often grows these buffers in place. Copying them
 * into idle blocks took longer in the game loop. */
#if defined(_WIN32) || defined(__APPLE__)
#define HXL_ARRAY_POOL 1
#else
#define HXL_ARRAY_POOL 0
#endif

typedef struct Mem {
    MemHdr head;
    void (*reclaim)(struct Mem *);  /* releases inactive storage before an allocation is denied */
    size_t used;        /* bytes currently allocated, headers included */
    size_t peak;
    size_t limit;       /* 0 = unlimited */
    struct Mem *up;     /* also charged for everything allocated here */
    long fail_after;    /* test hook: <0 disabled, otherwise allocations left before failure */
    int level;          /* host calls inside of each other */
    MemJump *oom;       /* active recovery point; required while allocating */
    size_t idle;        /* bytes in spare blocks, not part of used */
    MemHdr *spare[17];  /* freed blocks kept for reuse, by size in units of 16 bytes */
#if HXL_ARRAY_POOL
    MemHdr *arrays[10]; /* array storage, exact powers of two from 256 B to 128 KiB */
#endif
} Mem;

void mem_init(Mem *m);
void mem_free_all(Mem *m);
/* Both longjmp to m->oom on failure. The old block of a failed mem_realloc stays valid. */
void *mem_alloc(Mem *m, size_t n);
/* Headerless blocks owned by the GC. The caller records the returned allocation size
 * and releases each block before mem_free_all. No resize, scratch or adoption. */
void *mem_take_object(Mem *m, size_t *bytes);
void mem_give_object(Mem *m, void *p, size_t n);
void *mem_realloc(Mem *m, void *p, size_t n);
void *mem_grow_array(Mem *m, void *p, size_t n);
void mem_free_array(Mem *m, void *p);
void mem_drop_arrays(Mem *m);
void mem_free(Mem *m, void *p);
void mem_adopt(Mem *child, void *p); /* live block of child->up, already charged there */
/* Marks a block that nobody misses once the operation is abandoned: mem_drop_scratch frees it. */
void mem_scratch(Mem *m, void *p);
void *mem_temp(Mem *m, size_t n);             /* mem_alloc and mem_scratch in one */
void mem_drop_scratch(Mem *m, int level);     /* what was taken at this level or inside of it */
size_t mem_left(const Mem *m);                /* bytes until a limit is reached */
void mem_moved(Mem *m);                       /* the structure itself has a new address */
_Noreturn void mem_oom(Mem *m);
size_t mem_mul(Mem *m, size_t a, size_t b);   /* a * b, out of memory when that overflows */

/* ---- arena ---- blocks are only released together, by arena_free */
typedef struct ArenaBlock {
    struct ArenaBlock *next;
    size_t used, cap;
} ArenaBlock;

typedef struct Arena {
    Mem *mem;
    ArenaBlock *top;
} Arena;

void arena_init(Arena *a, Mem *m);
void arena_free(Arena *a);
void *arena_alloc(Arena *a, size_t n);        /* zeroed, 16-byte aligned */
char *arena_strndup(Arena *a, const char *s, size_t n);
#define ANEW(a, T) ((T *)arena_alloc((a), sizeof(T)))

/* Growable arena vectors. Old storage stays in the arena, so elements that somebody still points
 * to keep their contents, but no longer follow the vector. */
#define VEC(T) struct { T *v; int n, cap; }
#define VPUSH(a, vec, item) do { \
        if ((vec)->n == (vec)->cap) \
            (vec)->v = vec_grow((a), (vec)->v, (vec)->n, &(vec)->cap, sizeof *(vec)->v); \
        (vec)->v[(vec)->n++] = (item); \
    } while (0)
void *vec_grow(Arena *a, void *old, int n, int *cap, size_t elem);

/* ---- string buffer ---- its storage is scratch: an abandoned operation need not free it */
typedef struct Buf {
    Mem *mem;
    char *s;
    size_t n, cap;
} Buf;

void buf_init(Buf *b, Mem *m);
void buf_free(Buf *b);
void buf_put(Buf *b, const char *s, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, char c);
void buf_printf(Buf *b, const char *fmt, ...);
void buf_vprintf(Buf *b, const char *fmt, va_list ap);
void buf_utf8(Buf *b, uint32_t cp);
const char *buf_cstr(Buf *b);                 /* terminated; valid until the buffer changes */

/* ---- atoms ---- interned names living as long as the VM: equal names are the same pointer */
typedef struct Atom {
    struct Atom *next;
    void *rt;           /* cached runtime string */
    uint32_t len;
    uint32_t hash;
    int32_t order;      /* fields of an object are listed by this, see atom_n */
    int32_t kw;         /* token kind when a keyword, otherwise 0 */
    char s[];
} Atom;

typedef struct AtomTable {
    Arena arena;
    Atom **slots;
    uint32_t count, mask;
} AtomTable;

void atoms_init(AtomTable *t, Mem *m);
#ifndef HXL_SINGLE_FILE
void atoms_free(AtomTable *t);
#endif
Atom *atom_n(AtomTable *t, const char *s, size_t n);
Atom *atom(AtomTable *t, const char *s);
/* These two answer NULL when nobody has used the name. They never allocate. */
Atom *atom_find(const AtomTable *t, const char *s);
Atom *atom_find_prefixed(const AtomTable *t, const char *prefix, const char *s);

/* The hash behind the order in which the reference implementation lists names. */
uint32_t order_mix_word(uint32_t h, uint32_t word);
uint32_t order_mix_text(uint32_t h, const char *s, size_t n);
int32_t order_finish(uint32_t h);
int32_t order_hash_str(const char *s, size_t n);
int32_t order_hash_int(int64_t v);

/* ---- UTF-8 ---- */
int utf8_decode(const char *s, size_t n, uint32_t *cp);   /* bytes consumed, >=1 when n>0 */
int utf8_encode(uint32_t cp, char out[4]);
bool utf8_validate(const char *s, size_t n, size_t *chars);
static inline bool utf8_valid(const char *s, size_t n) {
    return utf8_validate(s, n, NULL);
}
size_t utf8_count(const char *s, size_t n);

/* ---- sources ---- */
/* "#line shown": the lines from index `line` of the table on are counted from there. */
typedef struct LineMark {
    int line, shown;
} LineMark;

typedef struct SrcFile {
    const char *path;       /* as shown to people */
    const char *asked;      /* the name it was loaded by, NULL when that is path */
    const char *text;
    size_t len;
    int *lines;             /* byte offset of each line start */
    int *chars;             /* the same in characters, lines itself for plain ASCII */
    int nlines;
    VEC(LineMark) marks;    /* in the order of their lines */
    bool is_std;
    bool quiet;             /* library code of this name is left out of stack traces */

    /* Interpolated code and code parsed by a macro: where its text stands in another file. */
    struct SrcFile *outer;  /* that file, NULL for ordinary sources */
    bool blank;             /* nothing is known about its text */
    bool within;            /* the text stands there as it is, so offsets add up */
    int shift;              /* offset of the code in the outer file */
    int span;               /* characters its code stands for there */

    struct SrcFile *kept;   /* the copy a program keeps of the line table, see kept_by */
    const void *kept_by;    /* the program for which kept is valid */
} SrcFile;

typedef struct Pos {
    SrcFile *f;
    int32_t lo, hi;         /* half-open byte range */
} Pos;

SrcFile *src_new(Arena *a, const char *path, const char *text, size_t len);
int src_chars(const SrcFile *f, int off);     /* characters before an offset, needs the text */
int src_line(const SrcFile *f, int off);      /* 1-based, or what #line says */
int src_line_start(const SrcFile *f, int off); /* the entry of the line table */
void src_mark_line(Arena *a, SrcFile *f, int off, int shown); /* numbers the lines after this one */
int src_col(const SrcFile *f, int off);       /* 1-based, in characters */
Pos pos_union(Pos a, Pos b);

/* ---- diagnostics ---- */
typedef struct Diag {
    bool set;
    char code[24];
    Pos pos;
    char *msg;              /* arena or tracked memory */
    struct Diag *next;      /* further errors that were found together with this one */
    bool follows;           /* only a consequence of an error that is noted already */
} Diag;

typedef VEC(Diag) Diags;

/* A warning or an info; the code is the name Haxe gives the kind of warning. */
typedef struct Note {
    bool warning;
    const char *code, *text;
    Pos pos;
} Note;

/* A place errors unwind to. The frames form a stack through Core.err. */
typedef struct ErrFrame {
    MemJump jb;
    struct ErrFrame *up;
} ErrFrame;

/* State shared by every compilation stage. */
typedef struct Core {
    Mem *mem;
    Arena arena;            /* syntax, types and typed trees; dropped after code generation */
    AtomTable *atoms;
    ErrFrame *err;
    bool classic;           /* explicit CLI message.reporting=classic */
    Diag diag;              /* the error that is being raised */
    Diags errors;           /* those that compiling went on after, see recover() */
    Diags tentative;        /* the same inside of attempt(), which may take them back */
    int unfinished;         /* declarations being worked on; an error leaves them half done */
    VEC(Note) notes;
    const char *arg;        /* argument the next error is about, consumed by it */
    bool arg_opt;
    bool arg_shown;         /* mistakes in the argument are reported like those of a statement */
    bool caught;            /* typing for a macro that may catch the error */
    int depth;              /* recursion guard for the recursive descent stages */
} Core;

/* Both record the diagnostic in Core.diag. hx_fail() then leaves by longjmp to the innermost
 * ErrFrame. */
void hx_describe(Core *c, const char *code, Pos p, const char *fmt, ...);
_Noreturn void hx_fail(Core *c, const char *code, Pos p, const char *fmt, ...);
_Noreturn void hx_rethrow(Core *c);           /* leaves again with the diagnostic at hand */
char *hx_sprintf(Core *c, const char *fmt, ...);
char *hx_join(Core *c, const char *a, const char *b, const char *d);
/* Bounded recursion: hx_enter fails when the program is nested too deeply. */
void hx_enter(Core *c, Pos p);
#define hx_leave(c) ((c)->depth--)

/* Numbers in text. None of these depends on the locale of the host. */
/* Reads a decimal number. used may be NULL, and so may m for less than 64 bytes. */
double hx_strtod(Mem *m, const char *s, size_t n, size_t *used);
void hx_digits(double d, int precision, char out[48]);       /* %g */
void hx_fmt_float(double d, char out[48]);
int32_t hx_f2i(double d);
int32_t hx_round_i(double d);

/* " (Suggestion: x)" for the names closest to want, or "". */
const char *hx_suggest(Core *c, const char *want, Atom **names, int n);
/* Those names themselves, each after lead. */
const char *hx_similar(Core *c, const char *want, Atom **names, int n, const char *lead,
                       int *count);

#endif
