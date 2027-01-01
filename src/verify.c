/* Bytecode verifier. Every operand of every instruction is checked before a program may run, so
 * the loop in vm.c indexes registers, constants, sites, prototypes and code without checks of its
 * own. A message from here means a mistake in code.c, never one in the program that was compiled.
 *
 * Sections: names of the instructions, the proof for direct calls from the host, operands and
 * control flow of one function, the whole program, disassembly for tests. */
#include "vm.h"

#include <stdio.h>

/* ORDER OP: one name for every OpCode in vm.h, grouped the way the enum is. A new instruction needs
 * its entry here, a case in verify_proto() and one in the loop run() of vm.c. */
const char *const op_names[I_COUNT] = {
    /* Constants and moves. */
    [I_NOP] = "nop", [I_K] = "const", [I_INT] = "int", [I_NULL] = "null", [I_BOOL] = "bool",
    [I_MOVE] = "move",
    /* Arithmetic: a = b op c. */
    [I_ADD] = "add", [I_SUB] = "sub", [I_MUL] = "mul", [I_DIV] = "div", [I_MOD] = "mod",
    [I_SHL] = "shl", [I_SHR] = "shr", [I_USHR] = "ushr", [I_AND] = "and", [I_OR] = "or",
    [I_XOR] = "xor",
    [I_EQ] = "eq", [I_NEQ] = "neq", [I_LT] = "lt", [I_LTE] = "lte", [I_GT] = "gt", [I_GTE] = "gte",
    /* One operand. */
    [I_ADDI] = "addi", [I_NEG] = "neg", [I_NOT] = "not", [I_BNOT] = "bnot", [I_LEN] = "len",
    [I_SOME] = "some",
    /* Jumps. */
    [I_JMP] = "jmp", [I_JT] = "jt", [I_JF] = "jf", [I_JNULL] = "jnull", [I_JNNULL] = "jnnull",
    /* Fields, statics and elements. */
    [I_GETF] = "getf", [I_SETF] = "setf", [I_GETS] = "gets", [I_SETS] = "sets", [I_GETI] = "geti",
    [I_SETI] = "seti",
    /* Objects, closures and cells. */
    [I_OBJ] = "obj", [I_ARR] = "arr", [I_PUSH] = "push", [I_CLOSURE] = "closure",
    [I_GETUP] = "getup", [I_CELL] = "cell", [I_CGET] = "cget", [I_CSET] = "cset",
    /* Calls and leaving a function. */
    [I_CALL] = "call", [I_CALLM] = "callm", [I_CALLF] = "callf", [I_NEW] = "new", [I_RET] = "ret",
    [I_RETN] = "retn", [I_THROW] = "throw",
    /* Type tests, enum values and caught values. */
    [I_IS] = "is", [I_CAST] = "cast", [I_ENUMIS] = "enumis", [I_ENUMISN] = "enumisn",
    [I_ENUMP] = "enump",
    [I_MKENUM] = "mkenum", [I_ENUMIX] = "enumix", [I_CATCH] = "catch", [I_STR] = "str",
    /* Arithmetic with an Int constant (N) or a Float constant (K) as c. */
    [I_ADDN] = "addn", [I_SUBN] = "subn", [I_MULN] = "muln", [I_MODN] = "modn",
    [I_SHLN] = "shln", [I_SHRN] = "shrn", [I_USHRN] = "ushrn", [I_ANDN] = "andn", [I_ORN] = "orn",
    [I_XORN] = "xorn",
    [I_ADDK] = "addk", [I_SUBK] = "subk", [I_MULK] = "mulk", [I_DIVK] = "divk",
    /* Comparison fused with the I_JT (T) or I_JF (F) behind it. */
    [I_EQT] = "eqt", [I_NEQT] = "neqt", [I_LTT] = "ltt", [I_LTET] = "ltet", [I_GTT] = "gtt",
    [I_GTET] = "gtet",
    [I_EQNT] = "eqnt", [I_NEQNT] = "neqnt", [I_LTNT] = "ltnt", [I_LTENT] = "ltent",
    [I_GTNT] = "gtnt", [I_GTENT] = "gtent",
    [I_EQF] = "eqf", [I_NEQF] = "neqf", [I_LTF] = "ltf", [I_LTEF] = "ltef", [I_GTF] = "gtf",
    [I_GTEF] = "gtef",
    [I_EQNF] = "eqnf", [I_NEQNF] = "neqnf", [I_LTNF] = "ltnf", [I_LTENF] = "ltenf",
    [I_GTNF] = "gtnf", [I_GTENF] = "gtenf",
    [I_ENUMT] = "enumt", [I_ENUMF] = "enumf",
    /* Jump tables. */
    [I_TABI] = "tabi", [I_TABS] = "tabs", [I_TABE] = "tabe",
    [I_MAPGET] = "mapget", [I_MAPSET] = "mapset", [I_MAPHAS] = "maphas",
    [I_MAPPUT] = "mapput",
};

/* The message for a rejected function, kept as long as the arena. */
static const char *describe_fault(Arena *arena, const Proto *f, int pc, const char *what) {
    char text[200];
    int n = snprintf(text, sizeof text, "bytecode of %s.%s at %d: %s", f->cls ? f->cls : "",
                     f->name ? f->name->s : "?", pc, what);
    size_t length = n > 0 ? (size_t)n : 0;
    if (length >= sizeof text)
        length = sizeof text - 1;
    return arena_strndup(arena, text, length);
}

/* ---- direct calls from the host ---- */

static bool is_number_kind(int kind) {
    return kind == CORE_INT || kind == CORE_FLOAT;
}

/* Decides Proto.scalar_leaf. hxl_call() runs such a function through vm_try_leaf(), without the
 * protected entry that recovers from exceptions and failed allocations. That is only sound when
 * nothing in the body can throw, allocate, call, jump or look at a value of unknown kind. So the
 * kind of every register is followed through straight-line code: 0 for one not written yet, else
 * CORE_INT, CORE_FLOAT or CORE_BOOL.
 *
 * Register and constant indices have been checked before. An instruction this function does not
 * know is no error, the function merely keeps the protected entry. */
static bool is_scalar_leaf(const Program *p, const Proto *f) {
    enum { MAX_REGS = 64, MAX_PARAMS = 32 };
    if (!f->tags || f->nregs > MAX_REGS || f->nargs < 0 || f->nargs > MAX_PARAMS)
        return false;
    if (f->ncap || f->nh || f->is_method || f->varargs || f->rest)
        return false;

    uint8_t kinds[MAX_REGS] = {0};
    for (int i = 0; i < f->nargs; i++) {
        int kind = f->tags[i].kind;
        if (!is_number_kind(kind) && kind != CORE_BOOL)
            return false;
        kinds[i] = (uint8_t)kind;
    }

    for (int i = 0; i < f->ncode; i++) {
        Insn in = f->code[i];
        unsigned b = in.u.r.b, c = in.u.r.c;
        int result;      /* the kind left in register a */
        switch (in.op) {
        case I_NOP:
            continue;
        case I_INT:
            result = CORE_INT;
            break;
        case I_BOOL:
            result = CORE_BOOL;
            break;
        case I_K:
            if (p->consts.v[in.u.d].t != V_FLOAT)
                return false;
            result = CORE_FLOAT;
            break;
        case I_MOVE:
            result = kinds[b];
            if (!result)
                return false;
            break;
        case I_NOT:
            if (kinds[b] != CORE_BOOL)
                return false;
            result = CORE_BOOL;
            break;
        case I_ADD: case I_SUB: case I_MUL: case I_DIV:
            if (!is_number_kind(kinds[b]) || !is_number_kind(kinds[c]))
                return false;
            if (in.op == I_DIV || kinds[b] == CORE_FLOAT || kinds[c] == CORE_FLOAT)
                result = CORE_FLOAT;
            else
                result = CORE_INT;
            break;
        case I_SHL: case I_SHR: case I_USHR: case I_AND: case I_OR: case I_XOR:
            if (kinds[b] != CORE_INT || kinds[c] != CORE_INT)
                return false;
            result = CORE_INT;
            break;
        case I_SHLN: case I_SHRN: case I_USHRN: case I_ANDN: case I_ORN: case I_XORN:
        case I_BNOT:
            if (kinds[b] != CORE_INT)
                return false;
            result = CORE_INT;
            break;
        case I_ADDI: case I_NEG:
        case I_ADDN: case I_SUBN: case I_MULN:
            result = kinds[b];
            if (!is_number_kind(result))
                return false;
            break;
        case I_ADDK: case I_SUBK: case I_MULK: case I_DIVK:
            if (!is_number_kind(kinds[b]) || p->consts.v[c].t != V_FLOAT)
                return false;
            result = CORE_FLOAT;
            break;
        case I_RET:
            return kinds[in.a] && kinds[in.a] == f->ret.kind;
        case I_RETN:
            return f->ret.kind == CORE_VOID;
        default:
            return false;
        }
        kinds[in.a] = (uint8_t)result;
    }
    return false;
}

/* ---- one function ---- */

/* The checks below leave the function that uses them with a message. They expect f, the
 * function, pc, the instruction, and arena, where the message goes. */
#define REJECT(what) return describe_fault(arena, f, pc, what)
#define CHECK_REG(x)                                                                               \
    do {                                                                                           \
        if ((int)(x) >= f->nregs)                                                                  \
            REJECT("register out of range");                                                       \
    } while (0)
/* count registers from first on */
#define CHECK_WINDOW(first, count)                                                                 \
    do {                                                                                           \
        if ((int)(first) + (int)(count) > f->nregs)                                                \
            REJECT("register window out of range");                                                \
    } while (0)
#define CHECK_INDEX(x, count)                                                                      \
    do {                                                                                           \
        if ((int64_t)(x) < 0 || (int64_t)(x) >= (count))                                           \
            REJECT("index out of range");                                                          \
    } while (0)

/* A call at register a with n arguments may use this many registers from a on. */
enum { CALL_ROOM = 9 };

/* A fused comparison takes its target from the jump behind it, which has to be there. */
static bool is_followed_by(const Proto *f, int pc, OpCode jump) {
    return pc + 1 < f->ncode && f->code[pc + 1].op == jump;
}

static bool is_text_constant(const Program *p, Insn in) {
    if (in.op != I_K || in.u.d < 0 || in.u.d >= p->consts.n)
        return false;
    Value v = p->consts.v[in.u.d];
    return v.t == V_OBJ && v.u.o->kind == O_STR;
}

/* I_TABI, I_TABS and I_TABE: the places of the table, then the jump for every other value. Places
 * are single jumps, or for I_TABS pairs of a text (I_NOP when empty) and its jump. The targets of
 * the jumps are checked when verify_proto() reaches them. */
static const char *verify_table(const Program *p, const Proto *f, int pc, Arena *arena) {
    const Insn in = f->code[pc];
    const bool pairs = in.op == I_TABS;
    CHECK_REG(in.a);
    if (pairs && in.u.r.b > 14)
        REJECT("table is too large");
    if (in.op == I_TABE)
        CHECK_INDEX(in.u.r.b, p->ctors.n);

    const int length = pairs ? 2 << in.u.r.b : in.u.r.c;
    if (length >= f->ncode - pc - 2)
        REJECT("table runs past the end");
    bool ends_search = !pairs;      /* looking for a text only stops at an empty place */
    for (int k = 0; k <= length; k++) {
        const Insn place = f->code[pc + 1 + k];
        if (pairs && k < length && k % 2 == 0) {
            if (place.op == I_NOP)
                ends_search = true;
            else if (!is_text_constant(p, place))
                REJECT("table without a text");
        } else if (place.op != I_JMP) {
            REJECT("table without a jump");
        }
    }
    if (!ends_search)
        REJECT("table is full");
    return NULL;
}

/* The closure takes registers of this function, or what this function captured itself. */
static bool has_valid_captures(const Proto *closure, const Proto *f) {
    for (int i = 0; i < closure->ncap; i++) {
        const CapDesc *capture = &closure->caps[i];
        if (capture->idx >= (capture->up ? f->ncap : f->nregs))
            return false;
    }
    return true;
}

static const char *verify_handlers(const Proto *f, Arena *arena) {
    for (int i = 0; i < f->nh; i++) {
        const Handler *h = &f->h[i];
        int pc = h->target;
        if (h->from < 0 || h->to > f->ncode || h->from >= h->to || pc < 0 || pc >= f->ncode)
            REJECT("bad exception range");
        if (f->code[pc].op != I_CATCH)
            REJECT("handler does not catch");
    }
    return NULL;
}

/* NULL when the function may run, else a message in the arena. Also sets Proto.scalar_leaf, which
 * stays false for everything that was not proven here.
 *
 * ORDER OP: every OpCode has a case. Instructions are grouped by the operands they have, see their
 * descriptions at OpCode in vm.h. */
const char *verify_proto(Program *p, Proto *f, Arena *arena) {
    f->scalar_leaf = false;
    int pc = 0;
    if (!f->code) {
        if (f->native || f->host)
            return NULL;
        REJECT("no body");
    }
    if (f->ncode < 1)
        REJECT("empty code");
    if (f->nregs < f->nargs || f->nregs > 65535)
        REJECT("bad register count");

    for (; pc < f->ncode; pc++) {
        Insn in = f->code[pc];
        if (in.op >= I_COUNT)
            REJECT("unknown opcode");
        switch ((OpCode)in.op) {
        /* no operands */
        case I_NOP: case I_RETN: case I_COUNT:
            break;

        /* register a */
        case I_INT: case I_NULL: case I_BOOL:
        case I_RET: case I_THROW: case I_CATCH: case I_STR: case I_SOME:
            CHECK_REG(in.a);
            break;
        case I_K:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.d, p->consts.n);
            break;
        case I_GETS: case I_SETS:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.d, p->nglobals);
            break;
        case I_CAST:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.d, p->classes.n);
            break;
        case I_GETUP:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.r.b, f->ncap);
            break;
        case I_CLOSURE:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.d, p->protos.n);
            if (!has_valid_captures(p->protos.v[in.u.d], f))
                REJECT("capture out of range");
            break;

        /* registers a and b; c is a number, or not used */
        case I_MOVE: case I_ADDI: case I_NEG: case I_NOT: case I_BNOT: case I_LEN:
        case I_PUSH: case I_CELL: case I_CGET: case I_CSET: case I_ENUMP: case I_ENUMIX:
        case I_ADDN: case I_SUBN: case I_MULN: case I_MODN:
        case I_SHLN: case I_SHRN: case I_USHRN: case I_ANDN: case I_ORN: case I_XORN:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            break;
        case I_ADDK: case I_SUBK: case I_MULK: case I_DIVK:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            CHECK_INDEX(in.u.r.c, p->consts.n);
            break;
        case I_GETF: case I_SETF:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            CHECK_INDEX(in.u.r.c, f->nsites);
            break;
        case I_IS:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            CHECK_INDEX(in.u.r.c, p->classes.n);
            break;
        case I_ENUMIS: case I_ENUMISN:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            CHECK_INDEX(in.u.r.c, p->ctors.n);
            break;

        /* registers a, b and c */
        case I_ADD: case I_SUB: case I_MUL: case I_DIV: case I_MOD:
        case I_SHL: case I_SHR: case I_USHR: case I_AND: case I_OR: case I_XOR:
        case I_EQ: case I_NEQ: case I_LT: case I_LTE: case I_GT: case I_GTE:
        case I_GETI: case I_SETI:
            CHECK_REG(in.a);
            CHECK_REG(in.u.r.b);
            CHECK_REG(in.u.r.c);
            break;

        /* a window of registers */
        case I_OBJ:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.r.c, p->shapes.n);
            CHECK_WINDOW(in.u.r.b, p->shapes.v[in.u.r.c].n);
            break;
        case I_ARR:
            CHECK_REG(in.a);
            CHECK_WINDOW(in.u.r.b, in.u.r.c);
            break;
        case I_MKENUM:
            CHECK_REG(in.a);
            CHECK_WINDOW(in.a, in.u.r.b);
            CHECK_INDEX(in.u.r.c, p->ctors.n);
            break;
        case I_CALL:
            CHECK_WINDOW(in.a, in.u.r.b + CALL_ROOM);
            break;
        case I_CALLM:
            CHECK_WINDOW(in.a, in.u.r.b + CALL_ROOM);
            CHECK_INDEX(in.u.r.c, f->nsites);
            break;
        case I_MAPGET: case I_MAPHAS: case I_MAPSET: case I_MAPPUT:
            if (in.u.r.b != (in.op == I_MAPGET || in.op == I_MAPHAS ? 2 : 3))
                REJECT("map access without its operands");
            /* fall through */
        case I_CALLF:
            CHECK_WINDOW(in.a, in.u.r.b + CALL_ROOM);
            CHECK_INDEX(in.u.r.c, p->protos.n);
            break;
        case I_NEW:
            CHECK_WINDOW(in.a, in.u.r.b + CALL_ROOM);
            CHECK_INDEX(in.u.r.c, p->classes.n);
            break;

        /* jumps: d is the instruction to go on with */
        case I_JT: case I_JF: case I_JNULL: case I_JNNULL:
            CHECK_REG(in.a);
            CHECK_INDEX(in.u.d, f->ncode);
            break;
        case I_JMP:
            CHECK_INDEX(in.u.d, f->ncode);
            break;

        /* comparisons fused with the jump behind them: of two registers, or of a with the Int d */
        case I_EQT: case I_NEQT: case I_LTT: case I_LTET: case I_GTT: case I_GTET:
        case I_EQF: case I_NEQF: case I_LTF: case I_LTEF: case I_GTF: case I_GTEF:
            CHECK_REG(in.u.r.b);
            CHECK_REG(in.u.r.c);
            /* fall through */
        case I_EQNT: case I_NEQNT: case I_LTNT: case I_LTENT: case I_GTNT: case I_GTENT:
        case I_EQNF: case I_NEQNF: case I_LTNF: case I_LTENF: case I_GTNF: case I_GTENF:
            CHECK_REG(in.a);
            if (!is_followed_by(f, pc, in.op < I_EQF ? I_JT : I_JF))
                REJECT("comparison without a jump");
            break;
        case I_ENUMT: case I_ENUMF:
            CHECK_REG(in.u.r.b);
            CHECK_INDEX(in.u.r.c, p->ctors.n);
            if (!is_followed_by(f, pc, in.op == I_ENUMT ? I_JT : I_JF))
                REJECT("comparison without a jump");
            break;

        case I_TABI: case I_TABS: case I_TABE: {
            const char *fault = verify_table(p, f, pc, arena);
            if (fault)
                return fault;
            break;
        }
        }
    }

    pc = f->ncode - 1;
    int last = f->code[pc].op;
    if (last != I_RET && last != I_RETN && last != I_JMP && last != I_THROW)
        REJECT("code runs past its end");
    const char *fault = verify_handlers(f, arena);
    if (fault)
        return fault;
    f->scalar_leaf = is_scalar_leaf(p, f);
    return NULL;
}

/* ---- the whole program ---- */

/* NULL when every function may run, else the message for the first one that may not. */
const char *verify_program(VM *vm, Program *p) {
    for (int i = 0; i < p->protos.n; i++) {
        const char *fault = verify_proto(p, p->protos.v[i], &vm->code);
        if (fault)
            return fault;
    }
    return NULL;
}

/* ---- disassembly, only for tests ---- */

#ifndef HXL_SINGLE_FILE
/* One line per instruction, cut at cap bytes. Returns the length of the whole text. */
int vm_disasm(const Proto *p, char *out, size_t cap) {
    size_t n = 0;
    for (int i = 0; i < p->ncode; i++) {
        Insn in = p->code[i];
        size_t room = out && n < cap ? cap - n : 0;
        int length = snprintf(out ? out + n : NULL, room, "%4d %-8s %u %u %u\n", i,
                              op_names[in.op], in.a, in.u.r.b, in.u.r.c);
        if (length < 0)
            return -1;
        n += (size_t)length;
    }
    return (int)n;
}
#endif
