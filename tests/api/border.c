/* What a host can do wrong or unexpectedly at the border, found by using the API from outside. */
#include "libhxl.h"
#include "check.h"

#include <locale.h>
#include <stdlib.h>

#define LOAD(vm, s) CHECK(hxl_compile(vm, "Main.hx", s, strlen(s)) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0))
#define FAILS(vm, call, text) do { CHECK(!(call)); CHECK(hxl_error(vm) && strstr(hxl_error(vm), text)); \
    if (hxl_error(vm) && !strstr(hxl_error(vm), text)) fprintf(stderr, "  %s\n", hxl_error(vm)); } while (0)

static int refuse_times;
static bool config(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)a;
    *out = hxl_int(5);
    return refuse_times-- > 0 ? hxl_fail(vm, "not ready") : true;
}
static void initializers(void) {
    static const char program[] = "extern class Host { static function config():Int; } class Main { static var n = 1; static var a = Host.config(); static var list:Array<Int> = [n++];"
        " static function f():Int return list.length * 100 + a * 10 + n; static function loop():Void {} static function main() {} }";
    HxlVM *vm = hxl_new();
    HxlValue r;
    CHECK(hxl_bind(vm, "Host.config", "() -> Int", config, NULL));
    LOAD(vm, program);
    refuse_times = 2;
    FAILS(vm, hxl_call(vm, "Main.f", 0, NULL, &r), "not ready");
    FAILS(vm, hxl_get_static(vm, "Main.n", &r), "not ready");
    CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 152);
    CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 152);
    /* the same after a limit */
    static const char slow[] = "class Main { static var sum = { var s = 0; for (i in 0...1000) s += i; s; } static var after = 'made'; static function f():String return after + sum; static function main() {} }";
    LOAD(vm, slow);
    hxl_limit_steps(vm, 300);
    FAILS(vm, hxl_call(vm, "Main.f", 0, NULL, &r), "Step limit");
    hxl_limit_steps(vm, 0);
    CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && !strcmp(r.as.string.bytes, "made499500"));
    static const char leaves[] = "class Main { static var a = { Sys.exit(3); 1; } static function f():Int return a; static function main() {} }";
    LOAD(vm, leaves);
    FAILS(vm, hxl_call(vm, "Main.f", 0, NULL, &r), "Sys.exit(3)");
    FAILS(vm, hxl_call(vm, "Main.f", 0, NULL, &r), "Sys.exit(3)");
    hxl_free(vm);
}

static void static_properties(void) {
    static const char program[] = "class Main { static var half = 21; public static var score(get, set):Int; static function get_score():Int return half * 2;"
        " static function set_score(v:Int):Int { if (v < 0) throw 'negative'; half = v >> 1; return v; }"
        " public static var shown(get, never):String; static function get_shown():String return '<' + half + '>';"
        " public static var kept(default, set):Int = 3; static function set_kept(v:Int):Int return kept = v * 10; static function main() {} }";
    HxlVM *vm = hxl_new();
    HxlValue r, v = hxl_int(10), bad = hxl_int(-1), text = hxl_string("x");
    CHECK(!hxl_get_static(vm, "Main.score", &r));
    LOAD(vm, program);
    CHECK(hxl_get_static(vm, "Main.score", &r) && r.as.i32 == 42);
    CHECK(hxl_set_static(vm, "Main.score", &v) && hxl_get_static(vm, "Main.half", &r) && r.as.i32 == 5);
    CHECK(hxl_get_static(vm, "Main.shown", &r) && !strcmp(r.as.string.bytes, "<5>"));
    FAILS(vm, hxl_set_static(vm, "Main.shown", &text), "Unknown variable Main.shown");
    FAILS(vm, hxl_set_static(vm, "Main.score", &bad), "negative");
    CHECK(hxl_exception(vm, &r) && !strcmp(r.as.string.bytes, "negative"));
    FAILS(vm, hxl_set_static(vm, "Main.score", &text), "argument 1 is String");
    CHECK(hxl_set_static(vm, "Main.kept", &v) && hxl_get_static(vm, "Main.kept", &r) && r.as.i32 == 10);      /* the variable itself, as with hxl_get */
    FAILS(vm, hxl_get_static(vm, "score", &r), "Unknown variable score");
    FAILS(vm, hxl_get_static(vm, NULL, &r), "Unknown variable");
    hxl_free(vm);
}

static int reloads, reloaded;
static void replacing(void *ud, const char *text, size_t n, bool error) {
    static const char other[] = "class Main { static function main() {} }";
    (void)text; (void)n; (void)error;
    reloads++;
    reloaded += hxl_reload(ud, "Main.hx", other, sizeof other - 1, NULL);
    reloaded += hxl_compile(ud, "Main.hx", other, sizeof other - 1);
}
static void replacing_while_compiling(void) {
    static const char program[] = "class M { macro public static function m() { trace('x'); return macro 7; } } class Main { static function f():Int return M.m(); static function main() {} }";
    HxlVM *vm = hxl_new();
    HxlValue r;
    hxl_output(vm, replacing, vm);
    LOAD(vm, program);
    CHECK(hxl_reload(vm, "Main.hx", program, sizeof program - 1, NULL));
    CHECK(reloads >= 2);
    CHECK_INT(reloaded, 0);
    CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 7);
    hxl_free(vm);
}

/* The source and its name are strings of the program that goes away. */
static void source_from_program(void) {
    static const char program[] = "class Main { static function src():String { var b = new StringBuf(); b.add('class Main { static function f():Int return 9; static function main() {} }'); for (i in 0...80) b.add(' // comment $i\\n'); return b.toString(); }"
        " static function name():String return ['Ma', 'in.hx'].join(''); static function both():Array<String> return [name(), src()]; static function main() {} }";
    for (int again = 0; again < 2; again++) {
        HxlVM *vm = hxl_new();
        HxlValue both, name, text, r;
        LOAD(vm, program);
        CHECK(hxl_call(vm, "Main.both", 0, NULL, &both) && hxl_at(vm, &both, 0, &name) && hxl_at(vm, &both, 1, &text));
        CHECK((again ? hxl_reload(vm, name.as.string.bytes, text.as.string.bytes, text.as.string.length, NULL) : hxl_compile(vm, name.as.string.bytes, text.as.string.bytes, text.as.string.length)));
        CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 9);
        hxl_free(vm);
    }
}

static bool show(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)vm; (void)n; (void)out; *(int *)ud = a[0].kind; return true; }
static bool make_player(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)n; (void)a; return hxl_native(vm, "Player", ud, NULL, NULL, out); }
static bool move(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)n; (void)out;
    CHECK(!hxl_pointer(vm, &a[0], "Other"));
    return hxl_pointer(vm, &a[0], "Entity") == ud && hxl_pointer(vm, &a[0], "Player") == ud;
}
static void types(void) {
    static const char program[] = "extern class Host { static function show(x:Int):Void; } extern class Entity { function move():Void; } extern class Other {} extern class Player extends Entity { function new():Void; }"
        " class P { public var a = 1; public var f:Float = 0; public function new() {} }"
        " class Main { static var F:Float = 0; static dynamic function change(n:Int):Int return n + 1; static function p():P return new P(); static function f():Void Host.show(3); static function go():Void new Player().move();"
        " static function wrong():String { var d:Dynamic = 5; return d; } static function half(x:Float):Float return x / 2; static function big(x:Float):Float return x + 1; static function nothing():String return null;"
        " static function sum(a:Int, ...r:Int):Int { for (x in r) a += x; return a; } static function count(...r:Array<Int>):Int return r.length; static function main() {} }";
    HxlVM *vm = hxl_new();
    HxlValue r, p, a[4] = {hxl_int(1), hxl_int(2), hxl_int(3), hxl_int(4)};
    int seen = -1, player;
    size_t n;
    CHECK(hxl_bind(vm, "Player.new", NULL, make_player, &player) && hxl_bind(vm, "Entity.move", NULL, move, &player));
    LOAD(vm, program);
    /* a signature that contradicts the program never reaches the function when it is bound after compiling */
    CHECK(hxl_bind(vm, "Host.show", "(String) -> Int", show, &seen));
    FAILS(vm, hxl_call(vm, "Main.f", 0, NULL, NULL), "declared as (Int) -> Void, the host provides (String) -> Int");
    CHECK_INT(seen, -1);
    CHECK(hxl_bind(vm, "Host.show", "(Int) -> Void", show, &seen));
    CHECK(hxl_call(vm, "Main.f", 0, NULL, NULL));
    CHECK_INT(seen, HXL_INT);
    CHECK(hxl_call(vm, "Main.go", 0, NULL, NULL));
    FAILS(vm, hxl_call(vm, "Main.wrong", 0, NULL, &r), "returned Int, expected String");
    CHECK(hxl_call(vm, "Main.nothing", 0, NULL, &r) && r.kind == HXL_NULL);
    CHECK(hxl_call(vm, "Main.change", 1, a, &r) && r.as.i32 == 2);
    FAILS(vm, hxl_call(vm, "Main.F", 1, a, &r), "does not hold a function");
    /* an Int given for a Float is one from then on */
    HxlValue most = hxl_int(INT32_MAX);
    CHECK(hxl_call(vm, "Main.big", 1, &most, &r) && r.kind == HXL_FLOAT && r.as.f64 == 2147483648.0);
    CHECK(hxl_set_static(vm, "Main.F", &most) && hxl_get_static(vm, "Main.F", &r) && r.as.f64 == 2147483647.0);
    /* rest parameters */
    CHECK(hxl_call(vm, "Main.sum", 1, a, &r) && r.as.i32 == 1);
    CHECK(hxl_call(vm, "Main.sum", 2, a, &r) && r.as.i32 == 3);
    CHECK(hxl_call(vm, "Main.sum", 4, a, &r) && r.as.i32 == 10);
    FAILS(vm, hxl_call(vm, "Main.sum", 0, NULL, &r), "Wrong number of arguments");
    CHECK(hxl_call(vm, "Main.count", 0, NULL, &r) && r.as.i32 == 0);
    HxlValue list, inner;
    CHECK(hxl_array(vm, &list) && hxl_keep(vm, &list) && hxl_put(vm, &list, 0, &a[1]) && hxl_put(vm, &list, 1, &a[2]));
    HxlValue whole[2] = {hxl_int(1), list};
    CHECK(hxl_call(vm, "Main.sum", 2, whole, &r) && r.as.i32 == 6);
    CHECK(hxl_array(vm, &inner) && hxl_keep(vm, &inner));
    HxlValue two[2] = {inner, inner};
    CHECK(hxl_call(vm, "Main.count", 1, &list, &r) && r.as.i32 == 2);
    (void)two;
    /* a reference under another kind */
    CHECK(hxl_call(vm, "Main.p", 0, NULL, &p));
    static const HxlKind kinds[] = {HXL_ARRAY, HXL_FUNCTION, HXL_NATIVE, HXL_OTHER};
    for (int i = 0; i < 4; i++) {
        HxlValue w = p;
        w.kind = kinds[i];
        CHECK(!hxl_length(vm, &w, &n));
        CHECK(!hxl_at(vm, &w, 0, &r));
        CHECK(!hxl_pointer(vm, &w, NULL));
        CHECK(!hxl_apply(vm, &w, 0, NULL, &r));
        CHECK(!hxl_enum(vm, &w, NULL, NULL));
        CHECK(!hxl_get(vm, &w, "a", &r));
        CHECK(hxl_error(vm) && *hxl_error(vm));
    }
    CHECK(hxl_get(vm, &p, "a", &r) && r.as.i32 == 1);
    hxl_free(vm);
}

static bool nested(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)a; (void)out;
    hxl_fail(vm, "first");
    HxlValue r;
    hxl_call(vm, "Main.inner", 0, NULL, &r);
    return false;
}
static bool quiet(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)vm; (void)ud; (void)n; (void)a; *out = hxl_int(1); return true; }
static bool latin(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)ud; (void)n; (void)a; (void)out; return hxl_fail(vm, "caf\xe9"); }
static void messages(void) {
    static const char program[] = "extern class Host { static function nested():Void; static function quiet():Int; static function latin():Void; }"
        " class Main { static function inner():Int return Host.quiet(); static function f():String { try Host.nested() catch (e) return e.message; return ''; }"
        " static function g():String { try Host.latin() catch (e) return e.message; return ''; } static function main() {} }";
    HxlVM *vm = hxl_new();
    HxlValue r, o, v = hxl_int(1);
    CHECK(hxl_bind(vm, "Host.nested", NULL, nested, NULL) && hxl_bind(vm, "Host.quiet", NULL, quiet, NULL) && hxl_bind(vm, "Host.latin", NULL, latin, NULL));
    LOAD(vm, program);
    CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && !strcmp(r.as.string.bytes, "first"));
    CHECK(hxl_call(vm, "Main.g", 0, NULL, &r) && !strcmp(r.as.string.bytes, "caf?"));
    CHECK(hxl_object(vm, &o));
    FAILS(vm, hxl_set(vm, &o, "\xe9", &v), "UTF-8");
    hxl_free(vm);
}

static void memory(void) {
    static const char program[] = "class Main { static var title = 'hello'; static function make(n:Int):Array<String> return [for (i in 0...n) 'text $i']; static function keepIt():Int return 1; public function new() {} public function m():Int return 1; static function one():Main return new Main(); static function main() {} }";
    static char text[1500000];
    memset(text, 'a', sizeof text);
    HxlVM *vm = hxl_new();
    HxlValue o, r, big = hxl_bytes(text, sizeof text), small = hxl_bytes(text, 100), it;
    LOAD(vm, program);
    CHECK(hxl_object(vm, &o) && hxl_keep(vm, &o));
    hxl_collect(vm);
    /* garbage goes before a limit is reported */
    hxl_limit_memory(vm, hxl_usage(vm).memory + (4u << 20));
    int good = 0;
    for (int i = 0; i < 20; i++) good += hxl_set(vm, &o, "text", &big);
    CHECK_INT(good, 20);
    CHECK(hxl_set(vm, &o, "text", &small));
    hxl_limit_memory(vm, 0);
    /* and without a limit it does not pile up */
    CHECK(hxl_call(vm, "Main.one", 0, NULL, &it) && hxl_keep(vm, &it));
    hxl_collect(vm);
    size_t before = hxl_usage(vm).memory;
    for (int i = 0; i < 200000; i++) {
        hxl_set(vm, &o, "text", &small);
        hxl_set_static(vm, "Main.title", &small);
        if (hxl_get(vm, &it, "m", &r)) hxl_release(vm, &r);
    }
    CHECK(hxl_usage(vm).memory < before + (24u << 20));
    /* borrowed strings end with their scope */
    size_t refs = hxl_usage(vm).references;
    for (int i = 0; i < 100000; i++) {
        size_t scope = hxl_scope(vm);
        CHECK(hxl_get_static(vm, "Main.title", &r));
        hxl_scope_end(vm, scope);
    }
    CHECK_INT(hxl_usage(vm).references, refs);
    size_t scope = hxl_scope(vm);
    HxlValue kept, lost;
    CHECK(hxl_array(vm, &kept) && hxl_keep(vm, &kept) && hxl_array(vm, &lost));
    hxl_scope_end(vm, scope);
    hxl_scope_end(vm, scope);
    hxl_scope_end(NULL, 0);
    CHECK_INT(hxl_scope(NULL), 0);
    size_t n;
    CHECK(hxl_length(vm, &kept, &n) && n == 0);
    CHECK(!hxl_length(vm, &lost, &n));
    CHECK(hxl_release(vm, &kept));
    hxl_free(vm);
}

/* Numbers do not follow the locale of the host. */
static void locales(void) {
    static const char *const names[] = {"C", "de_DE.UTF-8", "de_DE", "tr_TR.UTF-8", "fr_FR.UTF-8", ""};
    static const char program[] = "class Main { static function f():Float return 1.5; static function text():String return '${0.1 + 0.2} ${1e300} ${-2.5e-7} ' + Std.parseFloat('3.25') + haxe.Json.stringify({x: 1.5}) + haxe.Json.parse('[2.75]')[0] + switch 0.5 { case 0.5: ' half'; case _: ' no'; }; static function main() {} }";
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (!setlocale(LC_ALL, names[i])) continue;
        HxlVM *vm = hxl_new();
        HxlValue r;
        LOAD(vm, program);
        CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.f64 > 1.4);
        CHECK(hxl_call(vm, "Main.text", 0, NULL, &r));
        CHECK_STR(r.as.string.bytes, "0.300000000000000044 1e+300 -2.5e-07 3.25{\"x\":1.5}2.75 half");
        hxl_free(vm);
    }
    setlocale(LC_ALL, "C");
}

int main(void) {
    initializers();
    static_properties();
    replacing_while_compiling();
    source_from_program();
    types();
    messages();
    memory();
    locales();
    return CHECK_DONE();
}
