#include "run.h"

static Proto *find(VM *vm, const char *name) {
    for (int i = 0; i < vm->pr.protos.n; i++) {
        Proto *p = vm->pr.protos.v[i];
        if (p->cls && !strcmp(p->cls, "Main") && p->name && !strcmp(p->name->s, name)) return p;
    }
    return NULL;
}
int main(void) {
    HxlVM *vm = hxl_new();
    const char *src = "class Main { static function add(a:Int, b:Int):Int { try { return a + b; } catch (e:String) { return 0; } } static function main() { Sys.print(add(2, 3)); } }";
    CHECK_STR(run(vm, src), "5");
    CHECK(verify_program(vm, &vm->pr) == NULL);
    Proto *p = find(vm, "add");
    CHECK(p && p->nargs == 2 && p->nh == 1);
    if (!p) return CHECK_DONE();
    char text[4096];
    CHECK(vm_disasm(p, text, sizeof text) > 0);
    CHECK(strstr(text, "add") != NULL && strstr(text, "ret") != NULL);
    for (int i = 0; i < p->ncode; i++) CHECK(src_line(p->file, p->pos[i]) == 1);

    /* every damaged instruction must be refused */
    int adds = 0;
    for (int i = 0; i < p->ncode; i++) {
        Insn old = p->code[i];
        p->code[i].op = I_COUNT;
        CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
        p->code[i] = old;
        if (old.op == I_ADD) {
            adds++;
            p->code[i].a = (uint16_t)p->nregs;
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i] = (Insn){.op = I_JMP, .u.d = p->ncode};
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i] = (Insn){.op = I_K, .u.d = -1};
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i] = (Insn){.op = I_CALLF, .u.r = {.b = 0, .c = 65535}};
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i] = old;
        }
    }
    CHECK_INT(adds, 1);
    Insn last = p->code[p->ncode - 1];
    p->code[p->ncode - 1] = (Insn){.op = I_NOP};
    CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
    p->code[p->ncode - 1] = last;
    Handler h = p->h[0];
    p->h[0].target = p->ncode;
    CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
    p->h[0] = h;
    CHECK(verify_proto(&vm->pr, p, &vm->code) == NULL);

    /* comparisons and constants inside of instructions, on ints, floats, null and at the edges */
    src = "enum E { A(v:Int); B; } class Main {"
          " static function loop(n:Int):Int { var s = 0, i = 0; while (i < n) { if (i != 3 && s <= 65535) s += i * 3; i++; } return s; }"
          " static function pick(e:E):Int return switch e { case A(v): v - 1; case B: 65536; }"
          " static function num(a:Dynamic, f:Float):String return [a == 1, a != 1, a < 1, a <= 1, a > 1, a >= 1, f == 1, f < 0.5, !(f < 1), f != f].join(' ') + '|' + (a < 1 ? 1 : 0) + (f >= 1 ? 1 : 0) + (f != f ? 1 : 0);"
          " static function main() { Sys.print(loop(10) + ' ' + pick(A(8)) + ' ' + pick(B) + ' ' + num(1, Math.NaN) + ' ' + num(0.5, 1.5) + ' ' + num(null, 0));"
          " var k = 7; Sys.print(' ' + [k % 0 == 0, (-7 % 4) == -3, (k << 33) == 14, (-k >> 1) == -4, (-1 >>> 28) == 15, (k & 65535) == 7, (k - 65535) == -65528, (k ^ 65536) == 65543].join(' '));"
          " var x = 2.5; Sys.print(' ' + (x * 0.5) + ' ' + (x - 0.5) + ' ' + (x + 0.25) + ' ' + (x / 0.5) + ' ' + 1 / (-0.0 - 0)); } }";
    CHECK_STR(run(vm, src), "126 7 65536 true false false true false true false false true true|001 false true true true false false false false true"
                            " false|110 false true false false false false false true false false|000 false true true true true true true true 1.25 2 2.75 5 neg_infinity");
    static const char *const names[] = {"loop", "pick"};
    int pairs = 0;
    for (int k = 0; k < 2; k++) {
        p = find(vm, names[k]);
        CHECK(p != NULL);
        for (int i = 0; p && i < p->ncode; i++) if (p->code[i].op >= I_EQT && p->code[i].op <= I_ENUMF) {
            /* the second half has to be the jump that was compared for */
            Insn old = p->code[i + 1];
            pairs++;
            CHECK(old.op == I_JT || old.op == I_JF);
            p->code[i + 1].op = old.op == I_JT ? I_JF : I_JT;
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i + 1] = (Insn){.op = I_NOP};
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            p->code[i + 1] = old;
            CHECK(verify_proto(&vm->pr, p, &vm->code) == NULL);
        }
    }
    CHECK(pairs >= 5);
    /* tables of wide switches: each place is a jump, texts leave room, nothing reaches past the end */
    src = "enum E { A; B; C; D; F; G; H; I; J; K; L; } class Main {"
          " static function ints(n:Int) return switch n { case 5: 1; case 6: 2; case 7: 3; case 8: 4; case 9: 5; case 10: 6; case 11: 7; case 12: 8; case 13: 9; case 14: 10; case _: 0; }"
          " static function texts(s:String) return switch s { case 'a': 1; case 'b': 2; case 'c': 3; case 'd': 4; case 'e': 5; case _: 0; }"
          " static function enums(e:E) return switch e { case A: 1; case B: 2; case C: 3; case D: 4; case F: 5; case G: 6; case H: 7; case I: 8; case J: 9; case K: 10; case L: 11; }"
          " static function main() { Sys.print([ints(4), ints(5), ints(14), ints(15), texts('e'), texts('f'), texts(null), enums(A), enums(L)].join(' ')); } }";
    CHECK_STR(run(vm, src), "0 1 10 0 5 0 0 1 11");
    static const char *const wide[] = {"ints", "texts", "enums"};
    static const int table[] = {I_TABI, I_TABS, I_TABE};
    for (int k = 0; k < 3; k++) {
        p = find(vm, wide[k]);
        CHECK(p != NULL);
        if (!p) continue;
        CHECK(p->code[0].op == table[k]);
        const Insn head = p->code[0];
        const int n = k == 1 ? 2 << head.u.r.b : head.u.r.c;
#define DAMAGED(at, ...) do { const Insn old_ = p->code[at]; p->code[at] = (Insn){__VA_ARGS__}; \
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL); p->code[at] = old_; CHECK(verify_proto(&vm->pr, p, &vm->code) == NULL); } while (0)
        for (int i = 1; i <= n + 1; i++) {
            if (k == 1 && i <= n && i & 1) {
                DAMAGED(i, .op = I_JMP, .u.d = 1);
                DAMAGED(i, .op = I_K, .u.d = vm->pr.consts.n);
                continue;
            }
            DAMAGED(i, .op = I_NOP);
            DAMAGED(i, .op = I_JMP, .u.d = p->ncode);
        }
        DAMAGED(0, .op = head.op, .a = (uint16_t)p->nregs, .u.r = {head.u.r.b, head.u.r.c});
        DAMAGED(0, .op = head.op, .a = head.a, .u.r = {k == 1 ? 14 : k == 2 ? 65535 : head.u.r.b, 65535});
        if (k == 1) {       /* a full table would be searched for ever */
            Insn kept[64];
            const Insn text = p->code[1].op == I_K ? p->code[1] : p->code[3].op == I_K ? p->code[3] : p->code[5];
            CHECK(n < 64);
            memcpy(kept, p->code, sizeof *kept * (size_t)(n + 1));
            for (int i = 1; i <= n; i += 2) if (p->code[i].op == I_NOP) p->code[i] = text;
            CHECK(verify_proto(&vm->pr, p, &vm->code) != NULL);
            memcpy(p->code, kept, sizeof *kept * (size_t)(n + 1));
            CHECK(verify_proto(&vm->pr, p, &vm->code) == NULL);
        }
    }
    for (int i = 0; i < I_COUNT; i++) CHECK(op_names[i] != NULL);
    CHECK_STR(op_names[I_STR], "str");
    CHECK_STR(op_names[I_ENUMF], "enumf");
    hxl_free(vm);
    return CHECK_DONE();
}
