#include "ast.h"
#include "check.h"
#include <stdlib.h>

static Mem mem;
static AtomTable atoms;
static Core core;
static MemJump oom;
static char out[1 << 16];

static void put(const char *s) { strncat(out, s, sizeof out - strlen(out) - 1); }

static void dump(const Expr *e) {
    if (!e) { put("_"); return; }
    switch (e->k) {
    case E_INT: case E_FLOAT: case E_IDENT: put(e->name->s); return;
    case E_STRING: put("\""); put(e->name->s); put("\""); return;
    case E_BINOP: put("("); put(op_str(e->op)); put(" "); dump(e->a); put(" "); dump(e->b); put(")"); return;
    case E_UNOP: put(e->flag ? "(post" : "(pre"); put(op_str(e->op)); put(" "); dump(e->a); put(")"); return;
    case E_FIELD: dump(e->a); put(e->flag ? "?." : "."); put(e->name->s); return;
    case E_ARRAY: dump(e->a); put("["); dump(e->b); put("]"); return;
    case E_PAREN: put("{"); dump(e->a); put("}"); return;
    case E_CALL: dump(e->a); /* fall through */
    case E_ARRAYDECL: case E_BLOCK:
        put(e->k == E_CALL ? "<" : e->k == E_BLOCK ? "(block" : "[");
        for (int i = 0; i < e->args.n; i++) { if (i || e->k == E_BLOCK) put(" "); dump(e->args.v[i]); }
        put(e->k == E_CALL ? ">" : e->k == E_BLOCK ? ")" : "]");
        return;
    case E_TERNARY: case E_IF: put(e->k == E_IF ? "(if " : "(? "); dump(e->a); put(" "); dump(e->b); put(" "); dump(e->c); put(")"); return;
    case E_FUNCTION: put("(fn"); for (int i = 0; i < e->fn->args.n; i++) { put(" "); put(e->fn->args.v[i].name->s); }
        put(" => "); dump(e->fn->body); put(")"); return;
    case E_META: put("(@"); put(e->meta->name->s); put(" "); dump(e->a); put(")"); return;
    case E_RETURN: put("(ret "); dump(e->a); put(")"); return;
    case E_CAST: put("(cast "); dump(e->a); put(")"); return;
    case E_IS: put("(is "); dump(e->a); put(")"); return;
    case E_CHECKTYPE: put("(: "); dump(e->a); put(")"); return;
    case E_OBJECT: put("(obj"); for (int i = 0; i < e->fields.n; i++) { put(" "); put(e->fields.v[i].name->s); put("="); dump(e->fields.v[i].e); } put(")"); return;
    case E_VARS: put("(var"); for (int i = 0; i < e->vars.n; i++) { put(" "); put(e->vars.v[i].name->s); put("="); dump(e->vars.v[i].init); } put(")"); return;
    default: put("#"); return;
    }
}

static const char *fail_text(void) {
    snprintf(out, 256, "!%s:%d:%d", core.diag.code, src_line(core.diag.pos.f, core.diag.pos.lo),
             src_col(core.diag.pos.f, core.diag.pos.lo));
    return out;
}

static const char *ex(const char *src) {
    ErrFrame ef = {.up = NULL};
    out[0] = 0;
    core.err = &ef;
    core.depth = 0;
    SrcFile *f = src_new(&core.arena, "T.hx", src, strlen(src));
    if (mem_setjmp(ef.jb)) return fail_text();
    dump(parse_expr_string(&core, f, NULL, 0, false));
    return out;
}

static const char *mod(const char *src) {
    ErrFrame ef = {.up = NULL};
    core.err = &ef;
    core.depth = 0;
    SrcFile *f = src_new(&core.arena, "T.hx", src, strlen(src));
    if (mem_setjmp(ef.jb)) return fail_text();
    ModuleDecl *m = parse_module(&core, f, NULL);
    snprintf(out, sizeof out, "%d", m->decls.n);
    return out;
}

/* Extra arguments are files to parse; used for bulk checks from the shell. */
static int bulk(int argc, char **argv) {
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        FILE *fp = fopen(argv[i], "rb");
        if (!fp) return 2;
        static char text[1 << 21];
        size_t n = fread(text, 1, sizeof text - 1, fp);
        fclose(fp);
        ErrFrame ef = {.up = NULL};
        core.err = &ef;
        core.depth = 0;
        SrcFile *f = src_new(&core.arena, argv[i], text, n);
        if (mem_setjmp(ef.jb)) {
            printf("%s:%d: %s %s\n", argv[i], src_line(core.diag.pos.f, core.diag.pos.lo), core.diag.code, core.diag.msg);
            bad++;
            continue;
        }
        parse_module(&core, f, NULL);
    }
    printf("%d of %d rejected\n", bad, argc - 1);
    return 0;
}

int main(int argc, char **argv) {
    mem_init(&mem);
    if (mem_setjmp(oom)) return 2;
    mem.oom = &oom;
    atoms_init(&atoms, &mem);
    lex_keywords(&atoms);
    core.mem = &mem;
    core.atoms = &atoms;
    arena_init(&core.arena, &mem);
    if (argc > 1) return bulk(argc, argv);

    CHECK_STR(ex("4 * 7 % 3"), "(* 4 (% 7 3))");
    CHECK_STR(ex("8 | 6 & 3"), "(& (| 8 6) 3)");
    CHECK_STR(ex("b = a = 7"), "(= b (= a 7))");
    CHECK_STR(ex("(b = a) + 7"), "(+ {(= b a)} 7)");
    CHECK_STR(ex("a - b - c"), "(- (- a b) c)");
    CHECK_STR(ex("-a.b * c"), "(* (pre- a.b) c)");
    CHECK_STR(ex("-5 + -x"), "(+ -5 (pre- x))");
    CHECK_STR(ex("a + b ? c : d = e"), "(? (+ a b) c (= d e))");
    CHECK_STR(ex("x = a ? b : c"), "(= x (? a b c))");
    CHECK_STR(ex("a => b => c"), "(=> a (=> b c))");
    CHECK_STR(ex("i in 0...5"), "(in i (... 0 5))");
    CHECK_STR(ex("a >>= b >>> c >> 1"), "(>>= a (>> (>>> b c) 1))");
    CHECK_STR(ex("a > b"), "(> a b)");
    CHECK_STR(ex("a ?\?= b ?? c == d"), "(?\?= a (== (?? b c) d))");
    CHECK_STR(ex("a && b || c && d"), "(|| (&& a b) (&& c d))");
    CHECK_STR(ex("!a is T"), "(is (pre! a))");
    CHECK_STR(ex("x -> y -> x + y"), "(fn x => (@:implicitReturn (ret (fn y => (@:implicitReturn (ret (+ x y)))))))");
    CHECK_STR(ex("(a, ?b:Int = 2) -> {}"), "(fn a b => (@:implicitReturn (ret (block))))");
    CHECK_STR(ex("@:m a + b"), "(+ (@:m a) b)");
    CHECK_STR(ex("@:m a = b"), "(@:m (= a b))");
    CHECK_STR(ex("cast a + b"), "(cast (+ a b))");
    CHECK_STR(ex("cast(a, Int).x"), "(cast a).x");
    CHECK_STR(ex("{a: 1, \"b\": 2,}"), "(obj a=1 b=2)");
    CHECK_STR(ex("{ a; 1; }"), "(block a 1)");
    CHECK_STR(ex("f(1, [2, 3,],)[0]++"), "(post++ f<1 [2 3]>[0])");
    CHECK_STR(ex("if (a) b; else c"), "(if a b c)");
    CHECK_STR(ex("a?.b.c"), "a?.b.c");
    CHECK_STR(ex("1.a"), "1.a");
    CHECK_STR(ex("1. + 2"), "(+ 1. 2)");
    CHECK_STR(ex("(a) -> )"), "!PARSE_EXPR:1:8");
    CHECK_STR(ex("a +"), "!PARSE_EXPR:1:4");
    CHECK_STR(ex("f(1 2)"), "!PARSE_UNEXPECTED:1:5");
    CHECK_STR(ex("f(1,,2)"), "!PARSE_UNEXPECTED:1:5");
    CHECK_STR(mod("class A { function f() { var x = ; } }"), "!PARSE_EXPR:1:34");
    CHECK_STR(mod("class A {\n var a:Int\n var b:Int; }"), "!PARSE_SEMICOLON:3:2");
    CHECK_STR(mod("class A {} enum E { X; Y(a:Int, ?b:Array<Array<Int>>); }\ntypedef T = { > U, x:Int } abstract B(Int) to Int from Int {}"), "4");
    CHECK_STR(mod("class A { var final = 1; }"), "!PARSE_IDENTIFIER:1:15");
    /* Nesting is bounded rather than exhausting the C stack. */
    char deep[5000];
    memset(deep, '(', sizeof deep - 1);
    deep[sizeof deep - 1] = 0;
    CHECK(strncmp(ex(deep), "!LIMIT", 6) == 0);
    arena_free(&core.arena);
    atoms_free(&atoms);
    CHECK_INT(mem.used, 0);
    mem_free_all(&mem);
    return CHECK_DONE();
}
