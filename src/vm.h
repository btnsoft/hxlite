/* Runtime: values, heap objects, bytecode and the virtual machine state.
 *
 * Sections: values, heap objects, bytecode, methods and classes, the program, the register stack,
 * the machine, threads, then the functions of each runtime file under its name. */
#ifndef HXL_VM_H
#define HXL_VM_H
#include "common.h"
#include "libhxl.h"

#include <stdio.h>

typedef struct Obj Obj;
struct Compiler;

/* ---- values ---- */

/* The halves are always written whole (pad, w): a narrow store followed by a wide load of the same
 * place costs a stall on every current processor. */
typedef struct Value {
    uint64_t t; /* V_* */
    union {
        int32_t i; /* V_INT, V_BOOL */
        double f;
        Obj *o;
        struct {
            int32_t i, pad;
        } w;
    } u;
} Value;
enum { V_NULL, V_BOOL, V_INT, V_FLOAT, V_OBJ };

#define NULLV ((Value){.t = V_NULL, .u.w = {0, 0}})
#define INTV(x) ((Value){.t = V_INT, .u.w = {(x), 0}})
#define BOOLV(x) ((Value){.t = V_BOOL, .u.w = {(x) ? 1 : 0, 0}})
#define FLOATV(x) ((Value){.t = V_FLOAT, .u.f = (x)})
#define OBJV(x) ((Value){.t = V_OBJ, .u.o = (Obj *)(x)})

/* The NaN that the language names. Its lowest bit is set, which shows when the bytes are written
 * out; the ones that arithmetic makes are the machine's own. */
static inline double named_nan(void) {
    /* volatile, because compilers take one NaN for another */
    const volatile uint64_t kept = UINT64_C(0x7ff8000000000001);
    const uint64_t bits = kept;
    double d;
    memcpy(&d, &bits, sizeof d);
    return d;
}

/* ---- heap objects ----
 *
 * Every object starts with an Obj and is a member of the list vm->heap, except for classes: those
 * are permanent and live in the arena of the program. The collector never moves an object. A new
 * kind needs its contents in visit_children and free_object of vm.c. */

typedef enum {
    O_STR,
    O_NATIVE_STRING, /* immutable bytes indexed by byte, also stored in Str */
    O_ARR,
    O_ANON,
    O_INST,
    O_ENUM,
    O_FUNC,
    O_CELL,
    O_CLASS,
    O_MAP,
    O_BUF,
    O_BYTES,
    O_REGEX,
    O_HANDLE, /* of the compile time machine, see macro.h */
    O_NATIVE,
    O_PROCESS /* owns the child's pipes and wait handle, see os.c */
} ObjKindT;
struct Obj {
    uint8_t kind; /* O_* */
    uint8_t mark; /* reached by the collection under way */
    uint8_t perm; /* never swept */
    uint8_t flag; /* arrays: ARR_VECTOR, a packed element tag, or zero */
    uint32_t size; /* headerless allocation in bytes, or zero for ordinary storage */
    Obj *next;
};

/* UTF-8 with a zero byte behind it. */
typedef struct Str {
    Obj h;
    uint32_t len;  /* in bytes */
    uint32_t cps;  /* in characters; raw byte strings use len */
    uint32_t hash; /* 0 until str_hash is asked */
    Atom *atom;    /* the name with the same text, once somebody needed it */
    char s[];
} Str;
enum { ARR_MIN_CAP = 4, ARR_VECTOR = 4 };
typedef struct Arr {
    Obj h;
    Value *v;
    int n, cap;
    Value initial[]; /* small literals start in the same allocation as the header */
} Arr;

/* A large array built by push can share one scalar tag. Its external buffer then
 * holds int32_t payloads, with the same length and capacity units as before. */
static inline int arr_tag(const Arr *a) {
    return a->h.flag & (V_INT | V_BOOL);
}

static inline Value arr_get(const Arr *a, size_t i) {
    int tag = arr_tag(a);
    if (!tag)
        return a->v[i];
    int32_t x;
    memcpy(&x, (const unsigned char *)a->v + i * sizeof x, sizeof x);
    return (Value){.t = (uint64_t)tag, .u.w = {x, 0}};
}

/* False means the caller has to widen the array before storing v. */
static inline bool arr_store(Arr *a, size_t i, Value v) {
    int tag = arr_tag(a);
    if (!tag)
        a->v[i] = v;
    else if (v.t == (uint64_t)tag)
        memcpy((unsigned char *)a->v + i * sizeof(int32_t), &v.u.i, sizeof(int32_t));
    else
        return false;
    return true;
}

/* A structure: k[i] is the name of v[i], in the order the fields were set. */
typedef struct Anon_ {
    Obj h;
    Atom **k;
    Value *v;
    int n, cap;
} AnonO;
typedef struct Class Class;
typedef struct Proto Proto;
typedef struct Inst {
    Obj h;
    Class *cls;
    Value f[]; /* cls->nfields slots */
} Inst;
/* What a declared type accepts, for values that cross the border to the host. */
typedef struct Tag {
    uint8_t kind; /* CORE_* or TAG_*, 0 when anything goes */
    bool null, opt;
    Atom *cls;
    Class *rt;
} Tag;
/* A constructor of an enum. */
typedef struct Ctor {
    Atom *name;
    int index, n;
    Atom **args; /* names of the n arguments; NULL for a constructor that is a plain value */
    Class *en;
    Value single; /* that plain value, made when first needed */
    bool *opt;
    const char *shape;
    Tag *tags;
} Ctor;
typedef struct EnumV {
    Obj h;
    Ctor *c;
    int n;
    Value a[];
} EnumV;
typedef struct Func_ {
    Obj h;
    Proto *p;
    Value self; /* the receiver, when bound */
    int ncap;
    bool bound;  /* a method taken from an object: self goes in front of the arguments */
    Value cap[]; /* captured variables, see CapDesc */
} FuncO;
/* A local variable that a closure shares with the function around it. */
typedef struct Cell {
    Obj h;
    Value v;
} Cell;
typedef struct BufO {
    Obj h;
    char *s;
    size_t n, cap;
    size_t cps; /* characters in the n bytes */
} BufO;
typedef struct BytesO {
    Obj h;
    int n;
    uint8_t *b;
    bool regex; /* a compiled expression, which is nobody else's business */
} BytesO;

/* A pointer of the host. Its class is found by name in whatever program is loaded. */
typedef struct NativeO {
    Obj h;
    Atom *type;
    void *p;
    void (*drop)(void *user_data, void *p); /* NULL when somebody else releases the pointer */
    void *ud;
} NativeO;

typedef struct MapEnt {
    Value k, v;
    uint32_t hash;
    int next; /* 1 + the next entry of the same bucket, 0 at the end; MAP_HOLE once removed, the
                 place is taken back when the map grows */
} MapEnt;
enum { MAP_INT, MAP_STR, MAP_OBJ };
enum { MAP_HOLE = -1 };
/* Entries stay in the order of their insertion; buckets hold 1 + the index of their first entry. */
typedef struct MapO {
    Obj h;
    int mode; /* MAP_* */
    MapEnt *e;
    int *bucket;
    int nb;        /* buckets, a power of two */
    int n;         /* live entries */
    int used, cap; /* places of e in use, dead ones included, and allocated */
} MapO;

typedef struct HxlVM VM;
/* A function of the library written in C. a has n arguments and room for the missing ones, which
 * are null. False: it has thrown, the value is in vm->exc. */
typedef bool (*Native)(VM *vm, Value *a, int n, Value *ret);

/* ---- bytecode ---- */

/* ORDER OP
 *
 * An instruction is (op, a, b, c) or (op, a, d), see Insn. Below, a, b and c name registers of the
 * frame unless something else is said, and "a = ..." is the register that is written. A new opcode
 * needs
 *   - its name at the same place in op_names (verify.c),
 *   - its operands checked in verify_proto (verify.c), whose switch has no default so that the
 *     compiler warns about a missing case; scalar_leaf there may accept it when it can neither
 *     throw, allocate, jump nor call,
 *   - a case in run (vm.c), whose mask leaves room for 128 opcodes,
 *   - code that emits it (code.c).
 * Some families depend on the numbers. code.c gets from I_EQ.. to I_EQT.. or I_EQF.. and from there
 * to the N forms by their distance, verify.c tells T from F by I_EQF, and arith() in vm.c finds the
 * sign of I_ADD..I_XOR for its error texts by the distance from I_ADD. */
typedef enum OpCode {
    /* constants and copies: a = consts[d], the int d, null, the bool b, b */
    I_NOP, I_K, I_INT, I_NULL, I_BOOL, I_MOVE,

    /* a = b op c */
    I_ADD, I_SUB, I_MUL, I_DIV, I_MOD, I_SHL, I_SHR, I_USHR, I_AND, I_OR, I_XOR,
    I_EQ, I_NEQ, I_LT, I_LTE, I_GT, I_GTE,

    /* ADDI: a = b + c, a signed constant. NEG, NOT, BNOT: a = op b. LEN: a = length of the array b.
     * SOME: throws when a is null, writes nothing. */
    I_ADDI, I_NEG, I_NOT, I_BNOT, I_LEN, I_SOME,

    /* go on at instruction d: always, or when a is true, is not true, is null, is not null */
    I_JMP, I_JT, I_JF, I_JNULL, I_JNNULL,

    /* GETF: a = b.name, SETF: a.name = b, both with the name and the cache of sites[c].
     * GETS: a = globals[d], SETS: globals[d] = a. GETI: a = b[c], SETI: a[b] = c. */
    I_GETF, I_SETF, I_GETS, I_SETS, I_GETI, I_SETI,

    /* OBJ: a = a structure with the names of shapes[c] and values from the registers b on. ARR: a =
     * an array of the c registers from b on. PUSH: appends b to the array a. CLOSURE: a = a
     * function of protos[d], capturing what its caps list. GETUP: a = capture number b. CELL: a = a
     * new cell holding b. CGET: a = contents of the cell b. CSET: contents of the cell a = b. */
    I_OBJ, I_ARR, I_PUSH, I_CLOSURE, I_GETUP, I_CELL, I_CGET, I_CSET,

    /* b counts the arguments; the result replaces register a. See "call windows" in vm.c.
     * CALL: the function in a, arguments from a + 1. CALLM: the method named by sites[c] of the
     * receiver in a, arguments from a + 1. CALLF: protos[c], arguments from a on.
     * NEW: an instance of classes[c], arguments from a + 1; the result is the new object.
     * RET: returns a. RETN: returns null. THROW: throws a; b is 1 when a caught value goes on. */
    I_CALL, I_CALLM, I_CALLF, I_NEW, I_RET, I_RETN, I_THROW,

    /* IS: a = b is of classes[c]. CAST: throws unless a is null or of classes[d], writes nothing.
     * ENUMIS: a = b was made by ctors[c], an error for null. ENUMISN: the same, false for null.
     * ENUMP: a = argument number c of the enum value b. ENUMIX: a = index of the constructor of b.
     * MKENUM: a = a value of ctors[c] from the b registers from a on. CATCH: a = the exception;
     * only at the target of a handler. STR: views the caught value a in place as haxe.Exception (b
     * is 1) or as what it carries (0). */
    I_IS, I_CAST, I_ENUMIS, I_ENUMISN, I_ENUMP, I_MKENUM, I_ENUMIX, I_CATCH, I_STR,

    /* a = b op c with an int constant 0..65535 as c, in the order of I_ADD.. without I_DIV */
    I_ADDN, I_SUBN, I_MULN, I_MODN, I_SHLN, I_SHRN, I_USHRN, I_ANDN, I_ORN, I_XORN,

    /* a = b op consts[c], a float */
    I_ADDK, I_SUBK, I_MULK, I_DIVK,

    /* Compare b with c, or a with the int d (N), and carry out the I_JT (T) or I_JF (F) that
     * follows. Only the d of that jump is read, no register is written. */
    I_EQT, I_NEQT, I_LTT, I_LTET, I_GTT, I_GTET,
    I_EQNT, I_NEQNT, I_LTNT, I_LTENT, I_GTNT, I_GTENT,
    I_EQF, I_NEQF, I_LTF, I_LTEF, I_GTF, I_GTEF,
    I_EQNF, I_NEQNF, I_LTNF, I_LTENF, I_GTNF, I_GTENF,
    /* the same for I_ENUMIS (a = 0) and I_ENUMISN (a = 1): is b of ctors[c]? */
    I_ENUMT, I_ENUMF,

    /* A table of I_JMP follows, then the one for values that are not in it, then the tests one by
     * one, for values of another kind. a: the value, only read. TABI: c ints from b (signed) on.
     * TABS: 1 << b pairs of I_K with a string, or I_NOP, and its jump. TABE: c constructors of the
     * enum of ctors[b]. */
    I_TABI, I_TABS, I_TABE,

    /* CALLF of the function of the library that reads, writes or asks for an entry of a map: of
     * haxe.ds.NativeMap, or of the abstract haxe.ds.Map (PUT is its arrayWrite, which gives the
     * value back). Ordinary maps and keys are handled in place, the rest is called. */
    I_MAPGET, I_MAPSET, I_MAPHAS, I_MAPPUT,

    I_COUNT
} OpCode;

/* Texts of more bytes never enter a table for I_TABS, they are compared one by one. */
#define TABLE_TEXT 64

typedef struct Insn {
    uint16_t op, a;
    union {
        struct {
            uint16_t b, c;
        } r;
        int32_t d;
    } u;
} Insn;

/* An exception of the instructions from..to - 1 goes on at target, which is an I_CATCH. */
typedef struct Handler {
    int from, to, target;
} Handler;

/* A place that names a member. What the last access found is kept for the next one: cls with idx (a
 * field) or p (a method), or idx alone for a structure. */
typedef struct Site {
    Atom *name;
    Class *cls;
    Proto *p;
    int idx;
    int nul;          /* access on null, NUL_* */
    const char *want; /* what alone has this member, or NULL */
} Site;
enum {
    NUL_FIELD,      /* throws "field access on null" */
    NUL_READS_NULL, /* reads null; writing throws "Null Access" */
    NUL_ACCESS      /* throws "Null Access" */
};

/* Where a closure takes a captured value from: a register of the function around it, or, with up, a
 * capture of that function. */
typedef struct CapDesc {
    bool up;
    uint16_t idx;
} CapDesc;

/* A call at pc whose body stands for the caller in stack traces. Sorted by pc. */
typedef struct InlineSite {
    int pc, nargs;
    int32_t *args; /* source offsets of the arguments in the caller */
} InlineSite;

/* ---- methods and classes ---- */

/* A function: bytecode, or a native or host function when code is NULL. */
struct Proto {
    Atom *name;
    const char *cls;
    const char *full; /* with its class, once hxl_unbound was asked */
    bool foreign;     /* of an extern type of the program: the host has to provide it */
    int nargs, nregs;
    Insn *code;
    int32_t *pos;     /* source offset of every instruction */
    int32_t *ends;    /* optional CLI range ends in characters */
    const Pos *spans; /* the same as whole ranges of the source, only in programs of macros */
    InlineSite *inline_sites;
    int ninline;
    int ncode;
    SrcFile *file;
    Handler *h; /* inner ones first */
    int nh;
    Site *sites;
    int nsites;
    CapDesc *caps;
    int ncap;
    Native native;
    int host; /* >0: bound host function slot + 1, <0: unresolved extern */
    bool varargs, is_method;
    bool rest;        /* the last parameter collects what is left */
    bool inlined;     /* calls hold a copy of it and keep that one */
    int swap;         /* >0: stands for the value a program put in place of a static method */
    uint8_t map_op;   /* the I_MAP* that stands for a call of it, 0 for none */
    bool scalar_leaf; /* verified straight-line, no calls, allocation or throws; see vm_try_leaf */
    bool hidden;      /* library code that never shows up in a stack trace */
    int local;        /* number of a local function inside its parent, 0 for methods */
    Tag *tags, ret;   /* declared parameters without the receiver; NULL when not recorded */
    const char *sig;  /* "(Int, Float) -> Void" */
};

/* What a name of a class stands for. */
enum {
    E_NONE,
    E_FIELD_, /* idx: slot of the instance */
    E_METHOD,
    E_STATIC, /* idx: index in Program.globals */
    E_SMETHOD
};
typedef struct Entry {
    Atom *name;
    int kind, idx;
    Proto *p;
} Entry;
/* Open addressing by the hash of the name; at least one place is empty. */
typedef struct Table {
    Entry *e;
    uint32_t mask;
    int n;
} Table;
enum { CK_CLASS, CK_INTERFACE, CK_ENUM, CK_CORE };

struct Class {
    Obj h;
    Atom *name;
    int kind; /* CK_* */
    int core; /* CK_CORE: which value kind it stands for */
    Class *super;
    Class **ifaces; /* every implemented interface */
    int nif;
    Atom **fnames; /* instance slots */
    int nfields;
    Tag *ftags;                     /* declared types of the slots, NULL for library classes */
    const char **ftypes, **fshapes; /* as written; with every definition spelled out */
    Table inst;                     /* members of instances, inherited ones included */
    /* A method found on a miss of the per-site cache. A loop over several
     * subclasses then needs only one successful table lookup per subclass. */
    Atom *last_method_name;
    Proto *last_method;
    Table stat;                     /* statics of this class only */
    Ctor **ctors;
    int nctors;
    Proto *ctor;
    Proto *to_string;
    int text_field; /* 1 + the slot of a variable or dynamic function toString */
    Atom **ifields; /* reflection: declared instance and static names */
    int nifields;
    Atom **sfields;
    int nsfields;
    bool is_exception;
    bool plain_map; /* IntMap, StringMap or ObjectMap of the library, whose slot 0 is the MapO */
    bool closed; /* a built-in type whose fields are not reflected */
    bool regex;  /* EReg */
    AnonO *meta;
};
enum {
    CORE_INT = 1,
    CORE_FLOAT,
    CORE_BOOL,
    CORE_DYNAMIC,
    CORE_VOID,
    CORE_CLASS,
    CORE_ENUM,
    CORE_STRING,
    CORE_ARRAY,
    CORE_OTHER,
    TAG_OBJECT,
    TAG_FUNC,
    TAG_CLASS
};

/* The names of a structure literal. */
typedef struct Shape {
    int n;
    Atom **names;
} Shape;

typedef struct Frame {
    Proto *p;
    FuncO *fn; /* the closure being run, NULL for methods */
    Insn *pc;  /* the next instruction; the running loop writes its own copy back with SAVE */
    int base;  /* register 0 in the slots of its stack block */
    int res;   /* RES_* */
} Frame;
enum {
    RES_ENTRY = 1, /* started by a native: return to C */
    RES_KEEP = 2,  /* constructor: the result is the receiver */
    RES_SHIFT = 4  /* result goes one slot below the arguments */
};

/* ---- the program and what the host gives ---- */

typedef struct HostFn {
    char *name, *sig;
    HxlNativeI32 one;
    HxlNative fn;
    void *ud;
    bool late;
} HostFn;
/* A module given by hxl_source. */
typedef struct HostSource {
    char *path, *text;
    size_t len;
} HostSource;
/* A value lent to the host. A reference is good while the slot is live and has the same stamp. */
typedef struct RefSlot {
    Value v;
    uint64_t stamp;
    bool live;
    bool kept;     /* by hxl_keep: not borrowed any more */
    uint32_t next; /* list of free slots, see HxlVM.free_ref */
} RefSlot;

/* Everything one compilation has made. The arrays live in the arena HxlVM.code. */
typedef struct Program {
    VEC(Proto *) protos;
    VEC(Value) consts;
    VEC(Class *) classes;
    VEC(Ctor *) ctors;
    VEC(Shape) shapes;
    Value *globals; /* static variables */
    Tag *gtags;
    const char **gtypes, **gshapes; /* like Class.ftypes and fshapes */
    int nglobals;
    Proto *init, *main;
    Class *c_string, *c_array, *c_vector, *c_exception, *c_value_exception, *c_enum_value, *c_pos;
    bool compiled;   /* complete and verified */
    bool inited;     /* its static initializers have run */
    bool eof_elided; /* native file reads have no Eof prototype */
    /* data embedded by macros */
    struct Resource {
        const char *name;
        uint8_t *b;
        int n;
    } *res;
    int nres, cres;
    const char **flags; /* name, value of every define */
    int nflags;
    const char *no_main; /* why there is nothing to start */
    const char *file;    /* the main module, as it was given */
    Atom *last_owner;    /* class of last_static; non-owning, expires together with this program */
    Entry *last_static;  /* what hxl_call found last */
    int init_state;
} Program;

/* ---- the register stack ---- */

/* Registers live in a list of blocks, the newest one first. Frames never straddle blocks. The base
 * of each frame is relative to its own block. origin + base is its index in the logical register
 * stack. A block never moves, so pointers to registers stay good while deeper calls add blocks. */
typedef struct StackBlock {
    struct StackBlock *prev;
    int capacity; /* allocated slots */
    int safe;     /* the initialized prefix; behind it are leftovers that may name dead objects */
    int first;    /* first frame */
    int origin;   /* logical slot zero of this block */
    int limit;    /* remaining logical capacity from origin */
    Value slots[];
} StackBlock;
/* In slots of 16 bytes: a program starts with 8 KiB. */
enum { STACK_INITIAL = 512, STACK_RETAIN = 4096, STACK_VALUES = 1 << 20, THREAD_VALUES = 1 << 17 };
typedef struct StackConfig {
    int initial, maximum;
    int worker;     /* maximum of every thread but the first */
    bool automatic; /* the host has not chosen an initial size, so it may adapt */
} StackConfig;

/* ---- the machine ---- */

struct HxlVM {
    Mem mem; /* has to stay first, see vm_stack_trim */
    AtomTable atoms;
    AtomTable *at;     /* names; the compile time machine shares its owner's */
    struct HxlVM *sub; /* compile time machine while compiling */
    void *mac;
    Value host_ref; /* compile time machine: the error it made for one of the compiler */
    bool hard;  /* the exception ends the whole macro or call of the host, handlers are skipped */
    Arena code; /* bytecode, classes: lives as long as the program */
    Program pr;

    /* calls; the running thread's own, see Thread */
    StackBlock *stack;
    StackBlock *spare_blocks; /* left by finished calls, released when memory is short */
    StackConfig stack_config;
    size_t stack_bytes; /* of all blocks, spare ones included */
    Frame *frames;      /* moves when it grows */
    int nframes, cap_frames;
    int max_frames;
    int depth;              /* nested interpreter loops */
    struct Thread *threads; /* the first is the main one; NULL until a program starts another */
    struct Thread *cur;     /* the running one, NULL like threads */
    /* the running thread gives its turn away: its loop returns with the frames kept */
    bool leaving;

    /* the heap */
    Obj *heap;
    size_t bytes;   /* estimate of what is in use; exact right after a collection */
    size_t next_gc; /* a safe point collects when bytes is above this */
    long gcs;
    bool gc_stress; /* test hook: collect at every safe point */
    bool gc_off;
    Value exc;        /* what is being thrown */
    Value temps[256]; /* roots of values that C code holds, see ROOT */
    int ntemps;
    VEC(Obj *) gray;
    uint64_t steps, max_steps;
    unsigned permissions;

    /* what the host has given */
    HostFn *hosts;
    int nhosts;
    HostSource *sources;
    int nsources;
    char **defines; /* "name=value", from hxl_define */
    int ndefines;
    HxlResolve resolve;
    void *resolve_ud;

    /* what the host has been lent */
    RefSlot *refs; /* values the host may name, all of them roots */
    uint32_t nrefs, crefs;
    uint32_t free_ref;  /* index + 1 */
    uint32_t *borrowed; /* slots that end with the innermost scope */
    uint32_t nborrowed, cborrowed, scope;
    uint64_t stamp; /* of the next reference; never used twice */
    int busy;       /* calls from the host in progress, one inside the other */
    Value *swaps;   /* the values put in place of static methods */
    int nswaps;

    /* the string last indexed that is not ASCII, a character of it and where its bytes start */
    struct Str *str_at;
    uint32_t at_char, at_byte;

    /* host functions and errors */
    bool dropping; /* a drop of the host runs, maybe in the middle of a collection */
    char *fail;    /* why the running host function refuses */
    Value failed;  /* or what it throws */
    bool has_failed;
    Value thrown; /* what ended the last call from the host */
    bool has_thrown;
    const char *diag; /* what hxl_error tells: diag_buf, or a constant text */
    char *diag_buf;

    /* the last exception */
    SrcFile *exc_file; /* the innermost place with a source, NULL when there is none */
    bool building;     /* a compilation is under way */
    int exc_at; /* offset in characters */
    /* frames of the last exception, innermost first */
    struct TraceItem {
        Proto *p;
        int pos, at, end; /* source offset, index of the frame, end of the range */
    } *trace;
    int ntrace, ctrace;
    int caught_at;   /* only frames from the catching one on are shown */
    bool noted;      /* the frames of the current exception are already kept */
    bool exc_native; /* it began in a native, not in an instruction */

    /* the world outside */
    int exit_code;
    bool exiting; /* Sys.exit was called: every loop returns, no handler runs */
    void *out_ud;
    struct HxlFile *files; /* opened by the program, closed with the machine */
    int nfiles;
    void (*out)(void *ud, const char *s, size_t n, int fd);
    HxlOutput host_out;
    void *host_out_ud;
    uint32_t rng[4];
    const char *invocation; /* CLI argv[0], borrowed for the life of this VM */
    const char *eval_error; /* fixed diagnostic for a failure outside Haxe exception handling */
    char **args;
    int nargs;
    int to_str_depth;
    Buf errs;    /* written to Sys.stderr() and not shown yet */
    bool echoed; /* the C library's output buffer holds keys shown by Sys.getChar */
    Atom *a_length, *a_toString, *a_message, *a_value;
    const char *cwd;
};

/* ---- threads.c ---- */

/* Threads take turns and only change where one waits. exc, noted, caught_at and the fields of the
 * stack and the frames are those of HxlVM with the same name: saved here while another thread runs,
 * stale while this one does. */
typedef struct Thread {
    struct Thread *next;
    Value obj;  /* the sys.thread object that stands for it */
    Value body; /* the function it runs */
    Value exc;
    StackBlock *stack;
    Frame *frames;
    int nframes, cap_frames, max_frames, caught_at;
    bool noted;
    bool started;
    bool active; /* its loop is somewhere on the C stack */
    bool woken;
    bool deaf; /* only the clock ends the wait */
    double until;
    int base; /* vm->depth of its outermost loop */
} Thread;
bool thread_wait(VM *vm, double until, bool deaf);
void threads_drop(VM *vm);
void threads_cut(VM *vm, int depth);
void thread_return(VM *vm, struct Thread *t); /* t, NULL for the first, runs again */
Native thread_native(const char *name);
double vm_now(void);

/* ---- api.c ---- */

void vm_report(VM *vm, Buf *b);

/* ---- vm.c ---- */

/* Runs the current thread until it ends or waits. */
bool vm_resume(VM *vm, Value fn, bool fresh, bool *done);
void vm_init(VM *vm);
/* False without any effect when the call needs the guarded way; it never throws. */
bool vm_try_leaf(VM *vm, Proto *p, size_t argc, const HxlValue *args, HxlValue *out);
void vm_release(VM *vm);
StackBlock *vm_stack_root(VM *vm, int maximum);
void vm_stack_free(VM *vm, StackBlock *top);
void vm_stack_trim(Mem *mem);
void vm_restore_frames(VM *vm, int count);
/* True, with the reason in diag, while nothing may be asked of the VM. Allocates nothing. */
static inline bool vm_closed(VM *vm) {
    if (!vm)
        return true;
    if (vm->dropping)
        vm->diag = "The VM cannot be used while a host object is dropped";
    return vm->dropping;
}

/* Calls: false means that the value in vm->exc was thrown or, with vm->exiting, that the program
 * ends. Nothing here catches running out of memory; the host comes in through guarded() instead. */
bool vm_run(VM *vm, Value fn, Value *args, int n, Value *ret);
bool vm_call_proto(VM *vm, Proto *p, Value *args, int n, Value *ret);
bool vm_new(VM *vm, Class *c, Value *args, int n, Value *ret);

/* Throwing: all of these return false, for the caller to pass on. */
bool vm_throw_value(VM *vm, Value v);
bool vm_eval_error(VM *vm, const char *message);
bool vm_throw(VM *vm, const char *fmt, ...);
/* Check at the native operation, including calls through reflection and macros. */
#define REQUIRE_PERMISSION(vm, flags, operation)                                                    \
    do {                                                                                           \
        unsigned required = (flags);                                                               \
        if (((vm)->permissions & required) != required)                                            \
            return vm_throw((vm), "Permission denied: %s", (operation));                           \
    } while (0)
bool vm_unexpected(VM *vm, Value v, const char *want); /* the value has the wrong kind */
void vm_unwrap(VM *vm, Value *v);
bool vm_wrap(VM *vm, Value *v);

/* Collecting happens only at safe points: in the interpreter loop between instructions, and
 * wherever C code calls one of these. vm_alloc and the *_new functions never collect. */
void vm_gc(VM *vm);
void vm_pace(VM *vm);
void vm_room(VM *vm, size_t n); /* collects when n more bytes would not fit the budget */
/* Keeps a value alive across a safe point; the caller takes it off again by restoring ntemps. */
#define ROOT(vm, val) ((vm)->temps[(vm)->ntemps++] = (val))

Obj *vm_alloc(VM *vm, size_t n, int kind);
Str *str_new(VM *vm, const char *s, size_t n);
Str *str_from_bytes(VM *vm, const void *data, size_t length);
Str *str_raw(VM *vm, size_t n); /* the caller fills in the bytes, then calls str_done or sets cps */
void str_done(Str *s);
Value str_atom(VM *vm, Atom *a);
Atom *str_to_atom(VM *vm, Str *s);
Arr *arr_new(VM *vm, int cap);
void arr_push(VM *vm, Arr *a, Value v);
void arr_unpack(VM *vm, Arr *a); /* may collect, must be rooted */
void arr_reserve(VM *vm, Arr *a, int cap);
bool arr_resize(VM *vm, Arr *a, int size);
AnonO *anon_new(VM *vm, int cap);
void anon_set(VM *vm, AnonO *o, Atom *k, Value v);
Value *anon_get(AnonO *o, Atom *k);
FuncO *func_new(VM *vm, Proto *p, int ncap);
Inst *inst_new(VM *vm, Class *c);
Value vm_ctor_function(VM *vm, Ctor *ctor); /* natives.c */
EnumV *vm_new_enum(VM *vm, Ctor *ctor, int count);
Arr *keys_of(VM *vm, Value v); /* names of a structure or an object, keys of a map, or NULL */

bool vm_get_field(VM *vm, Value o, Atom *name, Value *out);
bool vm_set_field(VM *vm, Value o, Atom *name, Value v);
bool vm_swap_method(VM *vm, Entry *e, Value v);
Class *class_of(VM *vm, Value v);
Entry *table_get(Table *t, Atom *name);
void table_put(Arena *a, Table *t, Entry e);

bool val_eq(Value a, Value b);
int val_cmp(Value a, Value b, bool *ok);
bool val_is(VM *vm, Value v, Class *c);
bool to_str(VM *vm, Value v, Str **out); /* may run user code */
bool truthy(Value v);
static inline bool is_obj(Value v, int k) {
    return v.t == V_OBJ && v.u.o->kind == k;
}
#define AS(T, v) ((T *)(v).u.o)

bool vm_frames(VM *vm, Value *a, int n, Value *ret);
bool vm_span(const VM *vm, int i, Pos *at);

/* ---- host.c: values that cross the border ---- */

bool host_call(VM *vm, Proto *p, Value *a, int n, Value *ret);
bool tag_accepts(VM *vm, Tag *t, Value v);
const char *tag_name(const Tag *t);
const char *value_name(VM *vm, Value v);
Class *class_named(VM *vm, const char *name, size_t len);
Entry *static_entry(VM *vm, const char *name, bool method, Class **owner);
bool host_bind(VM *vm, const char *name, const char *sig, HxlNativeI32 one, HxlNative fn, void *ud);
bool same_signature(const char *a, const char *b);
void refs_clear(VM *vm); /* every reference of the host ends */
void set_error(VM *vm, const char *s);
bool guarded(VM *vm, Proto *p, Value *args, int n, Value *ret);
bool host_source(void *ud, struct Compiler *c, const char *path, const char **text, size_t *len);
extern const char out_of_memory[];
bool vm_start(VM *vm); /* static initializers, once */

/* ---- natives.c and natives_io.c ---- */

uint32_t str_hash(Str *s);
void map_like(VM *vm, MapO *m, const MapO *model); /* the same places, not yet filled */
void map_rehash(VM *vm, MapO *m);
enum { MAP_ODD_KEY = -2 };
int map_index(MapO *m, Value k);
void map_put(VM *vm, MapO *m, Value k, Value v);
void vm_put(VM *vm, const char *s, size_t n, int fd); /* output from outside, shown at once */
Native native_find(const char *name);
bool native_array_push(VM *vm, Value *a, int n, Value *ret);
Native macro_native(const char *name);
Native io_native(const char *name);
/* Numeric arguments of natives, given as a bit mask, that refuse null. */
#define NOT_NULL(mask)                                                                             \
    do {                                                                                           \
        for (int q_ = 0; (mask) >> q_; q_++)                                                       \
            if ((mask) >> q_ & 1 && a[q_].t == V_NULL)                                             \
                return vm_throw(vm, MSG_NULL_ACCESS);                                              \
    } while (0)

void resource_store(VM *vm, const char *name, const uint8_t *data, int length);
Value resource_names(VM *from, VM *to);
Value resource_data(VM *from, VM *to, const char *name); /* null when missing */
struct Resource *resource_named(VM *vm, const char *name);

/* ---- verify.c ---- */

const char *verify_program(VM *vm, Program *p);
const char *verify_proto(Program *p, Proto *f, Arena *a);
extern const char *const op_names[I_COUNT]; /* ORDER OP */
#ifndef HXL_SINGLE_FILE
int vm_disasm(const Proto *p, char *out, size_t cap);
#endif

/* ---- files.c and os.c ---- */

Native file_native(const char *name);
Native os_native(const char *name);
void os_close_process(Obj *o);
/* 0 nothing, 1 a file, 2 a folder, -1 unknown without the system */
int os_kind(VM *vm, const char *path);
bool os_drop(VM *vm, const char *path); /* removes an empty folder */
FILE *os_open(const char *path, const char *mode);
int os_unlink(const char *path);
/* To the standard output, past what Sys.getChar has shown. */
bool os_say(VM *vm, const char *s, size_t n);
bool os_say_flush(VM *vm);
#ifndef HXL_SINGLE_FILE
bool os_cli_enter(const char *path);
char *os_cli_absolute(const char *path); /* caller frees the returned path */
#endif
void os_stderr_bytes(const char *s, size_t n);
void os_nap(double seconds); /* gives the processor away for about that long, or less */
void errs_flush(VM *vm, bool done);
long os_hear(VM *vm, void *to, size_t n); /* Sys.stdin(): up to n bytes, 0 at the end */
/* Moves there, or tells the place when whence is -1; -1 fails. */
long os_hear_at(long offset, int whence);
int os_rename(const char *from, const char *to);
bool os_get_env(VM *vm, Value name, Value *ret);
void files_close(VM *vm);

/* ---- regex.c ---- */

BytesO *bytes_new(VM *vm, int n);
bool re_new(VM *vm, Value *a, int n, Value *ret);
bool re_template(VM *vm, Value *a, int n, Value *ret);
bool re_global(VM *vm, Value *a, int n, Value *ret);
bool re_exec(VM *vm, Value *a, int n, Value *ret);

#endif
