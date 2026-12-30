#include "lexer.h"
#include "check.h"

static Mem mem;
static AtomTable atoms;
static Core core;
static Define *defs;

static char out[4096];
static MemJump oom;

/* Renders a token stream; diagnostics become "!CODE:line:col". */
static const char *scan(const char *src) {
    Lexer lx;
    ErrFrame ef = {.up = NULL};
    out[0] = 0;
    SrcFile *f = src_new(&core.arena, "T.hx", src, strlen(src));
    core.err = &ef;
    if (mem_setjmp(ef.jb)) {
        snprintf(out + strlen(out), 200, "!%s:%d:%d", core.diag.code, src_line(core.diag.pos.f, core.diag.pos.lo),
                 src_col(core.diag.pos.f, core.diag.pos.lo));
        return out;
    }
    lex_init(&lx, &core, f, defs);
    for (;;) {
        Token t = lex_next(&lx);
        if (t.kind == T_EOF) return out;
        size_t n = strlen(out);
        snprintf(out + n, sizeof out - n, "%s%s%s%s", n ? " " : "", tok_str(&core, &t),
                 t.suffix && t.kind != T_REGEX ? "_" : "", t.suffix && t.kind != T_REGEX ? t.suffix->s : "");
    }
}

int main(void) {
    mem_init(&mem);
    if (mem_setjmp(oom)) return 2;
    mem.oom = &oom;
    atoms_init(&atoms, &mem);
    lex_keywords(&atoms);
    core.mem = &mem;
    core.atoms = &atoms;
    arena_init(&core.arena, &mem);
    Define ver = {atom(&atoms, "haxe_ver"), atom(&atoms, "4.307"), NULL};
    Define hx = {atom(&atoms, "haxe"), atom(&atoms, "4.3.7"), &ver};
    defs = &hx;

    CHECK_STR(scan(""), "");
    CHECK_STR(scan("0x1A 1_000 12 .5 1.5e-3"), "0x1A 1000 12 .5 1.5e-3");
    CHECK_STR(scan("1...5"), "1 ... 5");
    CHECK_STR(scan("5i32 0xFFu32 1.5f64 7_i64"), "5_i32 0xFF_u32 1.5_f64 7_i64");
    CHECK_STR(scan("a >> b >>= c"), "a > > b > > = c");
    CHECK_STR(scan("a<<=1 ?\?= ?? ?. x"), "a <<= 1 ?\?= ?? ?. x");
    CHECK_STR(scan("/* \" */ a // b '\r\nc"), "a c");
    CHECK_STR(scan("\"a\\nb\\u0041\\x42\\u{1F603}\""), "\"a\nbAB\xf0\x9f\x98\x83\"");
    CHECK_STR(scan("'x${ {'}'} }y'"), "\"x${ {'}'} }y\"");
    CHECK_STR(scan("~/a\\/b[0-9]+/gi"), "~/a/b[0-9]+/gi");
    CHECK_STR(scan("$x this fun function"), "$x keyword \"this\" fun keyword \"function\"");
    CHECK_STR(scan("#if (haxe_ver >= 4.3) a #else b #end c"), "a c");
    CHECK_STR(scan("#if foo a #elseif (haxe >= version(\"4.4.0\")) b #elseif !bar c #else d #end"), "c");
    CHECK_STR(scan("#if foo #if haxe a #else b #end #else z #end"), "z");
    /* diagnostics carry line and character columns */
    CHECK_STR(scan("var x = \"oops);\n"), "keyword \"var\" x =!LEX_STRING:1:9");
    CHECK_STR(scan("\"\xc3\x87\xc4\xb1\" \"\\q\""), "\"\xc3\x87\xc4\xb1\"!LEX_ESCAPE:1:7");
    CHECK_STR(scan("a\r\nb\r\n  \x01"), "a b!LEX_CHAR:3:3");
    CHECK_STR(scan("#if (\"std\" > 0) #end"), "!BAD_DIRECTIVE:1:6");
    CHECK_STR(scan("/* open"), "!LEX_COMMENT:1:1");
    CHECK_STR(scan("#if a\nb"), "!BAD_DIRECTIVE:1:1");
    CHECK_STR(scan("5i8"), "!LEX_NUMBER:1:1");
    /* ordering hashes used for reflection order */
    CHECK_INT(order_hash_str("", 0), 0);
    CHECK(order_hash_str("abcd", 4) != order_hash_str("abce", 4));
    SrcFile *f = src_new(&core.arena, "L", "a\n\r\nb\rc", 7);
    CHECK_INT(f->nlines, 4);
    CHECK_INT(src_line(f, 4), 3);
    CHECK_INT(src_line(f, 6), 4);
    CHECK_INT(src_line(f, 7), 4);

    arena_free(&core.arena);
    atoms_free(&atoms);
    CHECK_INT(mem.used, 0);
    mem_free_all(&mem);
    return CHECK_DONE();
}
