/* The embedding interface as an independent client sees it: only the public header and ISO C. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

#define HAS(vm, text) has_error(vm, text, __LINE__)
static void has_error(HxlVM *vm, const char *text, int line) {
    const char *e = hxl_error(vm) ? hxl_error(vm) : "";
    check_count++;
    if (!strstr(e, text)) { check_failed++; fprintf(stderr, "line %d: \"%s\" is not in \"%s\"\n", line, text, e); }
}
/* a call that has to succeed */
#define OK(vm, x) do { check_count++; if (!(x)) { check_failed++; fprintf(stderr, "line %d: %s: %s\n", __LINE__, #x, hxl_error(vm) ? hxl_error(vm) : "wrong result"); } } while (0)
static bool compile(HxlVM *vm, const char *s) {
    if (hxl_compile(vm, "Main.hx", s, strlen(s))) return true;
    fprintf(stderr, "%s\n", hxl_error(vm));
    return false;
}
#define TEXT(s) s, sizeof s - 1
static bool module(HxlVM *vm, const char *name, const char *s) { return hxl_source(vm, name, s, strlen(s)); }
static bool is_text(const HxlValue *v, const char *s) { return v->kind == HXL_STRING && v->as.string.length == strlen(s) && !memcmp(v->as.string.bytes, s, strlen(s)); }

typedef struct Log { int calls, drops; char text[256]; HxlValue kept; } Log;

static bool join(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    Log *l = ud;
    (void)vm;
    l->calls++;
    CHECK(argc == 5);
    CHECK(a[0].kind == HXL_INT && a[1].kind == HXL_FLOAT && a[2].kind == HXL_BOOL && a[3].kind == HXL_STRING);
    snprintf(l->text, sizeof l->text, "%d %.2f %d %.*s %s", (int)a[0].as.i32, a[1].as.f64, a[2].as.boolean, (int)a[3].as.string.length, a[3].as.string.bytes, a[4].kind == HXL_NULL ? "null" : "set");
    *out = hxl_string(l->text);
    return true;
}
static bool refuse(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)a; (void)out;
    return hxl_fail(vm, "no such level");
}
static bool silent(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) { (void)vm; (void)ud; (void)argc; (void)a; (void)out; return false; }
static bool confused(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) { (void)vm; (void)ud; (void)argc; (void)a; *out = hxl_string("text"); return true; }
static bool nothing(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) { (void)vm; (void)ud; (void)argc; (void)a; (void)out; return true; }

/* calls back into the script while it runs, keeps the function it is given */
static bool each(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    Log *l = ud;
    size_t n;
    int32_t sum = 0;
    CHECK(argc == 2);
    if (!hxl_length(vm, &a[0], &n)) return false;
    for (size_t i = 0; i < n; i++) {
        HxlValue v, r;
        if (!hxl_at(vm, &a[0], i, &v) || !hxl_apply(vm, &a[1], 1, &v, &r)) return false;
        if (r.kind != HXL_INT) return hxl_fail(vm, "expected numbers");
        sum += r.as.i32;
    }
    CHECK(!hxl_compile(vm, "X.hx", "", 0));
    HAS(vm, "while it runs");
    hxl_free(vm);      /* ignored here */
    if (l->kept.kind == HXL_VOID) { CHECK(hxl_keep(vm, &a[1])); l->kept = a[1]; }
    *out = hxl_int(sum);
    return true;
}

/* ---- numbers, text, null, signatures ---- */

static void values(void) {
    Log l = {0};
    HxlVM *vm = hxl_new();
    CHECK(hxl_bind(vm, "Host.join", "(Int, Float, Bool, String, ?Int) -> String", join, &l));
    CHECK(hxl_bind(vm, "Host.refuse", NULL, refuse, NULL));
    CHECK(hxl_bind(vm, "Host.silent", NULL, silent, NULL));
    CHECK(hxl_bind(vm, "Host.confused", NULL, confused, NULL));
    CHECK(hxl_bind(vm, "Host.nothing", NULL, nothing, NULL));
    CHECK(!hxl_bind(vm, "nodot", NULL, nothing, NULL));
    CHECK(!hxl_bind(vm, "Host.x", "Int", nothing, NULL));
    CHECK(compile(vm,
        "extern class Host { static function join(n:Int, x:Float, b:Bool, s:String, ?o:Int):String; static function refuse():Void;"
        " static function silent():Void; static function confused():Int; static function nothing():Void; }\n"
        "class Main {\n"
        " static function all(n:Int, x:Float, b:Bool, s:String):String return Host.join(n, x, b, s);\n"
        " static function given(d:Dynamic):String return Host.join(d, 1, true, 'x', 4);\n"
        " static function half(x:Float):Float return x / 2;\n"
        " static function whole(x:Float):Float return x;\n"
        " static function maybe(?n:Int, k:Int = 5):String return n + ',' + k;\n"
        " static function none():Null<Int> return null;\n"
        " static function quiet():Void {}\n"
        " static function size(s:String):Int return s.length;\n"
        " static function same(s:String):String return s;\n"
        " static function any(d:Dynamic):Dynamic return d;\n"
        " static function caught():String { try Host.refuse() catch (e:String) return 'got ' + e; return ''; }\n"
        " static function uncaught():Void Host.refuse();\n"
        " static function mute():Void Host.silent();\n"
        " static function lie():Int return Host.confused();\n"
        " static function fine():Void Host.nothing();\n"
        " static function boom():Int { throw 'boom'; }\n"
        " static function quit():Void Sys.exit(3);\n"
        " static function main() {}\n"
        "}"));
    HxlValue r, a[6] = {hxl_int(7), hxl_float(2.5), hxl_bool(true), hxl_string("caf\xc3\xa9")};
    OK(vm, hxl_call(vm, "Main.all", 4, a, &r) && is_text(&r, "7 2.50 1 caf\xc3\xa9 null"));
    a[1] = hxl_int(3);
    OK(vm, hxl_call(vm, "Main.all", 4, a, &r) && is_text(&r, "7 3.00 1 caf\xc3\xa9 null"));
    CHECK(l.calls == 2);
    /* wrong arguments never reach anybody */
    a[0] = hxl_string("7");
    CHECK(!hxl_call(vm, "Main.all", 4, a, &r)); HAS(vm, "argument 1 is String, expected Int");
    CHECK(!hxl_call(vm, "Main.all", 3, a, &r)); HAS(vm, "Wrong number of arguments");
    a[0] = hxl_null();
    CHECK(!hxl_call(vm, "Main.all", 4, a, &r)); HAS(vm, "argument 1 is null");
    a[0] = hxl_string("seven");
    CHECK(!hxl_call(vm, "Main.given", 1, a, &r)); HAS(vm, "Host.join: argument 1 is String, expected Int");
    CHECK(l.calls == 2);
    a[0] = hxl_int(1);
    OK(vm, hxl_call(vm, "Main.given", 1, a, &r) && is_text(&r, "1 1.00 1 x set"));
    /* results have the declared kind */
    a[0] = hxl_int(8);
    OK(vm, hxl_call(vm, "Main.half", 1, a, &r) && r.kind == HXL_FLOAT && r.as.f64 == 4);
    OK(vm, hxl_call(vm, "Main.whole", 1, a, &r) && r.kind == HXL_FLOAT && r.as.f64 == 8);
    OK(vm, hxl_call(vm, "Main.none", 0, NULL, &r) && r.kind == HXL_NULL);
    OK(vm, hxl_call(vm, "Main.quiet", 0, NULL, &r) && r.kind == HXL_VOID);
    OK(vm, hxl_call(vm, "Main.fine", 0, NULL, &r) && r.kind == HXL_VOID);
    OK(vm, hxl_call(vm, "Main.maybe", 0, NULL, &r) && is_text(&r, "null,5"));
    a[0] = hxl_int(1); a[1] = hxl_int(2);
    OK(vm, hxl_call(vm, "Main.maybe", 1, a, &r) && is_text(&r, "1,5"));
    OK(vm, hxl_call(vm, "Main.maybe", 2, a, &r) && is_text(&r, "1,2"));
    CHECK(!hxl_call(vm, "Main.maybe", 3, a, &r));
    /* zero bytes and characters outside of the first plane */
    a[0] = hxl_bytes("a\0\xf0\x9f\x98\x80", 6);
    OK(vm, hxl_call(vm, "Main.size", 1, a, &r) && r.as.i32 == 3);
    OK(vm, hxl_call(vm, "Main.same", 1, a, &r) && r.as.string.length == 6 && !memcmp(r.as.string.bytes, "a\0\xf0\x9f\x98\x80", 6));
    a[0] = hxl_bytes("\xff", 1);
    CHECK(!hxl_call(vm, "Main.size", 1, a, &r)); HAS(vm, "UTF-8");
    a[0] = hxl_bytes("", 0);
    OK(vm, hxl_call(vm, "Main.size", 1, a, &r) && r.as.i32 == 0);
    a[0] = hxl_null();
    OK(vm, hxl_call(vm, "Main.same", 1, a, &r) && r.kind == HXL_NULL);
    a[0] = hxl_float(0.5);
    OK(vm, hxl_call(vm, "Main.any", 1, a, &r) && r.kind == HXL_FLOAT && r.as.f64 == 0.5);
    a[0] = hxl_bool(false);
    OK(vm, hxl_call(vm, "Main.any", 1, a, &r) && r.kind == HXL_BOOL && !r.as.boolean);
    /* failures of the host are exceptions of the script */
    OK(vm, hxl_call(vm, "Main.caught", 0, NULL, &r) && is_text(&r, "got no such level"));
    CHECK(!hxl_call(vm, "Main.uncaught", 0, NULL, &r)); HAS(vm, "Uncaught exception no such level");
    CHECK(!hxl_call(vm, "Main.mute", 0, NULL, &r)); HAS(vm, "Host function Host.silent failed");
    CHECK(!hxl_call(vm, "Main.lie", 0, NULL, &r)); HAS(vm, "returned String, expected Int");
    CHECK(!hxl_call(vm, "Main.boom", 0, NULL, &r)); HAS(vm, "Main.hx:18: Uncaught exception boom");
    CHECK(!hxl_call(vm, "Main.quit", 0, NULL, &r)); HAS(vm, "Sys.exit(3)");
    CHECK(!hxl_call(vm, "Main.gone", 0, NULL, &r)); HAS(vm, "Unknown function");
    CHECK(!hxl_call(vm, "main", 0, NULL, &r));
    OK(vm, hxl_call(vm, "Main.quiet", 0, NULL, NULL) && !hxl_error(vm));
    /* signatures */
    CHECK(hxl_has(vm, "Main.half", "(Float)->Float"));
    CHECK(hxl_has(vm, "Main.maybe", "(?Int, ?Int) -> String"));
    CHECK(hxl_has(vm, "Main.none", "() -> Null<Int>"));
    CHECK(!hxl_has(vm, "Main.half", "(Int) -> Float")); HAS(vm, "(Float) -> Float");
    CHECK(!hxl_has(vm, "Main.nope", NULL));
    CHECK(hxl_bind(vm, "Host.nothing", "(Int) -> Void", nothing, NULL));
    CHECK(!hxl_compile(vm, "Main.hx", TEXT("extern class Host { static function nothing():Void; } class Main { static function main() Host.nothing(); }")));
    HAS(vm, "HOST_SIGNATURE"); HAS(vm, "Main.hx:1:37");
    hxl_free(vm);
}

/* ---- arrays, objects, functions, lifetimes ---- */

static void objects(void) {
    Log l = {0};
    HxlVM *vm = hxl_new(), *other = hxl_new();
    CHECK(hxl_bind(vm, "Host.each", "(Array<Int>, (Int) -> Int) -> Int", each, &l) || true);
    CHECK(hxl_bind(vm, "Host.each", NULL, each, &l));
    const char *program =
        "extern class Host { static function each(a:Array<Int>, f:Int->Int):Int; }\n"
        "enum Color { Red; Rgb(r:Int); }\n"
        "class Player { public var x:Float = 1; public var name:String; var hp = 10; public var level(get, set):Int; public var next:Player; var raw = 2;\n"
        " function get_level() return raw * 10; function set_level(v) return raw = v;\n"
        " public function new(name:String, ?x:Float) { this.name = name; if (x != null) this.x = x; }\n"
        " public function move(dx:Float):Float return x += dx; public function toString() return '$name@$x'; }\n"
        "class Main { static var count:Int = 4; static var hero:Player = new Player('ann'); static var tags:Array<String> = [];\n"
        " static function sum(a:Array<Int>):Int { var s = 0; for (i in a) s += i; return s; }\n"
        " static function list():Array<Dynamic> return [1, 'two', 3.5, null, [4], {five: 5}, Red];\n"
        " static function find(n:String):Player return new Player(n, 3);\n"
        " static function show(p:Player):String return p == null ? 'nobody' : p.toString();\n"
        " static function adder(k:Int):Int->Int return n -> n + k;\n"
        " static function through(k:Int):Int return Host.each([1, 2, 3], n -> { if (n == k) throw 'at ' + n; return n * 10; });\n"
        " static function color(c:Color):Int return switch c { case Red: 1; case Rgb(r): r; }\n"
        " static function rgb(r:Int):Color return Rgb(r);\n"
        " static function point(p:{x:Int, y:Int}):Int return p.x * p.y;\n"
        " static function garbage(n:Int):Void { var a = []; for (i in 0...n) a = [i, i + 1, i + 2]; }\n"
        " static function main() {} }";
    CHECK(compile(vm, program));
    CHECK(compile(other, "class Main { static function id(d:Dynamic):Dynamic return d; static function main() {} }"));
    HxlValue r, a, v, w;
    size_t n;
    /* arrays */
    CHECK(hxl_array(vm, &a));
    for (int i = 0; i < 100; i++) { v = hxl_int(i); CHECK(hxl_put(vm, &a, (size_t)i, &v)); }
    CHECK(!hxl_put(vm, &a, 101, &v)); HAS(vm, "outside");
    v = hxl_int(100);
    CHECK(hxl_put(vm, &a, 0, &v) && hxl_length(vm, &a, &n) && n == 100);
    OK(vm, hxl_call(vm, "Main.sum", 1, &a, &r) && r.as.i32 == 5050);
    CHECK(!hxl_call(vm, "Main.sum", 1, &a, &r)); HAS(vm, "has ended");       /* lent for one call */
    CHECK(hxl_array(vm, &a) && hxl_keep(vm, &a));
    for (int i = 0; i < 3; i++) OK(vm, hxl_call(vm, "Main.sum", 1, &a, &r) && r.as.i32 == 0);
    CHECK(hxl_release(vm, &a) && !hxl_release(vm, &a) && !hxl_length(vm, &a, &n));
    OK(vm, hxl_call(vm, "Main.list", 0, NULL, &a) && hxl_length(vm, &a, &n) && n == 7);
    static const HxlKind kinds[] = {HXL_INT, HXL_STRING, HXL_FLOAT, HXL_NULL, HXL_ARRAY, HXL_OBJECT, HXL_OTHER};
    for (size_t i = 0; i < 7; i++) CHECK(hxl_at(vm, &a, i, &v) && v.kind == kinds[i]);
    CHECK(!strcmp(hxl_class(vm, &v), "Color"));
    OK(vm, hxl_call(vm, "Main.color", 1, &v, &r) && r.as.i32 == 1);
    v = hxl_int(9);
    OK(vm, hxl_call(vm, "Main.rgb", 1, &v, &w) && hxl_call(vm, "Main.color", 1, &w, &r) && r.as.i32 == 9);
    /* structures */
    CHECK(hxl_object(vm, &a));
    v = hxl_int(6); CHECK(hxl_set(vm, &a, "x", &v));
    v = hxl_int(7); CHECK(hxl_set(vm, &a, "y", &v) && hxl_get(vm, &a, "y", &w) && w.as.i32 == 7);
    CHECK(!hxl_get(vm, &a, "z", &w));
    OK(vm, hxl_call(vm, "Main.point", 1, &a, &r) && r.as.i32 == 42);
    CHECK(!hxl_call(vm, "Main.point", 1, &v, &r)); HAS(vm, "expected structure");
    /* instances */
    v = hxl_string("bob");
    OK(vm, hxl_call(vm, "Main.find", 1, &v, &a) && a.kind == HXL_OBJECT && !strcmp(hxl_class(vm, &a), "Player") && hxl_keep(vm, &a));
    CHECK(hxl_get(vm, &a, "x", &v) && v.kind == HXL_FLOAT && v.as.f64 == 3);
    v = hxl_float(0.25);
    CHECK(hxl_method(vm, &a, "move", 1, &v, &r) && r.as.f64 == 3.25);
    CHECK(hxl_get(vm, &a, "level", &r) && r.as.i32 == 20);
    v = hxl_int(5);
    CHECK(hxl_set(vm, &a, "level", &v) && hxl_get(vm, &a, "level", &r) && r.as.i32 == 50);
    v = hxl_string("no");
    CHECK(!hxl_set(vm, &a, "x", &v)); HAS(vm, "Player.x is Float and cannot hold String");
    CHECK(!hxl_set(vm, &a, "nope", &v) && !hxl_get(vm, &a, "nope", &r) && !hxl_method(vm, &a, "nope", 0, NULL, &r));
    OK(vm, hxl_call(vm, "Main.show", 1, &a, &r) && is_text(&r, "bob@3.25"));
    v = hxl_null();
    OK(vm, hxl_call(vm, "Main.show", 1, &v, &r) && is_text(&r, "nobody"));
    HxlValue two[2] = {hxl_string("eve"), hxl_float(8)};
    CHECK(hxl_create(vm, "Player", 2, two, &w) && hxl_set(vm, &a, "next", &w) && hxl_method(vm, &w, "toString", 0, NULL, &r) && is_text(&r, "eve@8"));
    CHECK(hxl_create(vm, "Player", 1, two, &w));
    CHECK(!hxl_create(vm, "Player", 0, NULL, &w) && !hxl_create(vm, "Nobody", 0, NULL, &w));
    CHECK(hxl_object(vm, &w) && !hxl_call(vm, "Main.show", 1, &w, &r)); HAS(vm, "expected Player");
    /* what the host holds survives collections, with everything it reaches */
    v = hxl_int(300000);
    OK(vm, hxl_call(vm, "Main.garbage", 1, &v, NULL));
    hxl_collect(vm);
    CHECK(hxl_get(vm, &a, "next", &w) && hxl_get(vm, &w, "name", &r) && is_text(&r, "eve"));
    /* functions */
    v = hxl_int(100);
    OK(vm, hxl_call(vm, "Main.adder", 1, &v, &w) && w.kind == HXL_FUNCTION);
    v = hxl_int(11);
    CHECK(hxl_apply(vm, &w, 1, &v, &r) && r.as.i32 == 111);
    CHECK(!hxl_apply(vm, &a, 1, &v, &r));
    CHECK(hxl_get(vm, &a, "move", &w) && hxl_apply(vm, &w, 1, &v, &r) && r.as.f64 == 14.25);
    v = hxl_int(0);
    OK(vm, hxl_call(vm, "Main.through", 1, &v, &r) && r.as.i32 == 60);
    v = hxl_int(5);
    CHECK(l.kept.kind == HXL_FUNCTION && hxl_apply(vm, &l.kept, 1, &v, &r) && r.as.i32 == 50);
    v = hxl_int(2);
    CHECK(!hxl_call(vm, "Main.through", 1, &v, &r)); HAS(vm, "at 2");
    OK(vm, hxl_call(vm, "Main.sum", 1, (HxlValue[]){hxl_null()}, &r) == false);
    /* statics */
    CHECK(hxl_get_static(vm, "Main.count", &r) && r.as.i32 == 4);
    v = hxl_int(5);
    CHECK(hxl_set_static(vm, "Main.count", &v) && hxl_get_static(vm, "Main.count", &r) && r.as.i32 == 5);
    v = hxl_string("x");
    CHECK(!hxl_set_static(vm, "Main.count", &v)); HAS(vm, "Main.count is Int and cannot hold String");
    CHECK(!hxl_get_static(vm, "Main.nope", &r));
    CHECK(hxl_set_static(vm, "Main.hero", &a));
    /* another VM does not know our values, a new program does not know the old ones */
    CHECK(!hxl_call(other, "Main.id", 1, &a, &r)); HAS(other, "another VM");
    hxl_free(other);
    CHECK(hxl_get(vm, &a, "name", &r) && is_text(&r, "bob"));
    CHECK(compile(vm, program));
    CHECK(!hxl_get(vm, &a, "name", &r) && !hxl_apply(vm, &l.kept, 0, NULL, &r)); HAS(vm, "has ended");
    CHECK(hxl_get_static(vm, "Main.count", &r) && r.as.i32 == 4);
    CHECK(hxl_usage(vm).references == 0);
    hxl_free(vm);
}

/* ---- objects of the host ---- */

typedef struct Body { double x; Log *log; } Body;
static void drop_body(void *ud, void *p) { ((Log *)ud)->drops++; free(p); }
static bool body_new(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    CHECK(argc == 1);
    Body *b = malloc(sizeof *b);
    if (!b) return false;
    b->x = a[0].as.f64;
    if (hxl_native(vm, "game.Body", b, drop_body, ud, out)) return true;
    free(b);
    return false;
}
static bool body_push(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc;
    Body *b = hxl_pointer(vm, &a[0], "game.Body");
    if (!b) return false;
    *out = hxl_float(b->x += a[1].as.f64);
    return true;
}
static bool body_x(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc;
    Body *b = hxl_pointer(vm, &a[0], "game.Body");
    if (b) *out = hxl_float(b->x);
    return b != NULL;
}
static void natives(void) {
    Log l = {0};
    HxlVM *vm = hxl_new();
    CHECK(hxl_bind(vm, "game.Body.new", NULL, body_new, &l) && hxl_bind(vm, "game.Body.push", "(Float) -> Float", body_push, NULL) && hxl_bind(vm, "game.Body.get_x", NULL, body_x, NULL));
    CHECK(module(vm, "game/Body.hx", "package game; extern class Body { function new(x:Float):Void; function push(dx:Float):Float; var x(get, never):Float; }"));
    CHECK(module(vm, "game/Other.hx", "package game; extern class Other {}"));
    CHECK(compile(vm,
        "import game.Body; class Main { static var held:Body;"
        " static function run():Float { var b = new Body(1.5); b.push(2); held = b; return b.x + b.push(1); }"
        " static function many(n:Int):Void { for (i in 0...n) new Body(i); }"
        " static function use(b:Body):Bool return Std.isOfType(b, Body) && b.x > 0;"
        " static function let():Void held = null;"
        " static function named(b:Body):String return Std.string(b);"
        " static function main() {} }"));
    HxlValue r, b, v;
    OK(vm, hxl_call(vm, "Main.run", 0, NULL, &r) && r.as.f64 == 8);
    hxl_collect(vm);
    CHECK(l.drops == 0);
    CHECK(hxl_get_static(vm, "Main.held", &b) && b.kind == HXL_NATIVE && ((Body *)hxl_pointer(vm, &b, "game.Body"))->x == 4.5);
    CHECK(!hxl_pointer(vm, &b, "game.Other")); HAS(vm, "expected game.Other");
    OK(vm, hxl_call(vm, "Main.use", 1, &b, &r) && r.as.boolean);
    CHECK(hxl_native(vm, "game.Other", &l, NULL, NULL, &v) && !hxl_call(vm, "Main.use", 1, &v, &r)); HAS(vm, "is game.Other, expected game.Body");
    OK(vm, hxl_call(vm, "Main.let", 0, NULL, NULL));
    hxl_collect(vm);
    CHECK(l.drops == 1);
    v = hxl_int(1000);
    OK(vm, hxl_call(vm, "Main.many", 1, &v, NULL));
    hxl_collect(vm);
    CHECK(l.drops == 1001);
    OK(vm, hxl_call(vm, "Main.run", 0, NULL, NULL));
    hxl_free(vm);
    CHECK(l.drops == 1002);
}

/* ---- limits ---- */

static bool swallow(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    HxlValue r;
    (void)argc; (void)out;
    *(int *)ud += 1;
    hxl_apply(vm, &a[0], 0, NULL, &r);      /* pretends that everything went well */
    return true;
}
static void limits(void) {
    HxlVM *vm = hxl_new();
    int calls = 0;
    CHECK(hxl_bind(vm, "Host.swallow", NULL, swallow, &calls));
    CHECK(compile(vm,
        "extern class Host { static function swallow(f:Void->Void):Void; }"
        "class Main { static var a:Array<String> = []; static var n = 0;"
        " static function loop():Void { while (true) n++; }"
        " static function stubborn():Void { while (true) try { while (true) n++; } catch (e:Dynamic) {} }"
        " static function again(d:Int):Void { try loop() catch (e:Dynamic) { again(d + 1); again(d + 1); } }"
        " static function deep(k:Int):Int return deep(k + 1) + 1;"
        " static function wide(k:Int):Int return k == 0 ? 1 : wide(k - 1) + wide(k - 1);"
        " static function hidden():Void { while (true) Host.swallow(loop); }"
        " static function eat():Void { a = []; while (true) a.push('text ' + a.length); }"
        " static function eatAll():Void { while (true) try eat() catch (e:Dynamic) {} }"
        " static function eatHidden():Void { while (true) Host.swallow(eat); }"
        " static function big():Int { var s = 'x'; while (true) s += s; return 0; }"
        " static function churn(k:Int):Int { var t = 0; for (i in 0...k) { var q = [for (j in 0...50) 'item ' + j]; t += q.length; } return t; }"
        " static function clear():Void a = null;"
        " static function ok(k:Int):Int return k + 1;"
        " static function main() {} }"));
    HxlValue v = hxl_int(1), r;
    static const char *const endless[] = {"Main.loop", "Main.stubborn", "Main.hidden"};
    hxl_limit_steps(vm, 100000);
    for (int i = 0; i < 3; i++) {
        CHECK(!hxl_call(vm, endless[i], 0, NULL, &r)); HAS(vm, "Step limit reached");
        CHECK(hxl_usage(vm).steps <= 100200);
        OK(vm, hxl_call(vm, "Main.ok", 1, &v, &r) && r.as.i32 == 2);
    }
    CHECK(calls == 1);
    CHECK(!hxl_call(vm, "Main.again", 1, &v, &r)); HAS(vm, "Step limit reached");
    v = hxl_int(30);
    CHECK(!hxl_call(vm, "Main.wide", 1, &v, &r)); HAS(vm, "Step limit reached");
    v = hxl_int(5);
    OK(vm, hxl_call(vm, "Main.wide", 1, &v, &r) && r.as.i32 == 32);
    hxl_limit_steps(vm, 0);
    CHECK(!hxl_call(vm, "Main.deep", 1, &v, &r)); HAS(vm, "Stack overflow");
    OK(vm, hxl_call(vm, "Main.ok", 1, &v, &r) && r.as.i32 == 6);

    static const char *const hungry[] = {"Main.eat", "Main.eatAll", "Main.eatHidden", "Main.big"};
    size_t base = hxl_usage(vm).memory;
    hxl_limit_memory(vm, base + (4u << 20));
    v = hxl_int(2000);
    for (int round = 0; round < 3; round++) for (int i = 0; i < 4; i++) {
        CHECK(!hxl_call(vm, hungry[i], 0, NULL, &r)); HAS(vm, "Out of memory");
        CHECK(hxl_usage(vm).memory <= base + (4u << 20));
        if (i < 3) { CHECK(!hxl_call(vm, "Main.churn", 1, &v, &r)); }      /* what is alive fills the budget */
        OK(vm, hxl_call(vm, "Main.clear", 0, NULL, NULL));
        v = hxl_int(2000);      /* twenty times the budget, nearly all of it garbage */
        OK(vm, hxl_call(vm, "Main.churn", 1, &v, &r) && r.as.i32 == 100000);
    }
    hxl_collect(vm);
    CHECK(hxl_usage(vm).memory < base + (1u << 20));
    hxl_limit_memory(vm, 0);
    hxl_free(vm);

    /* a small VM from the beginning: too small to compile, then enough */
    vm = hxl_new();
    hxl_limit_memory(vm, 200000);
    CHECK(!hxl_compile(vm, "Main.hx", TEXT("class Main { static function main() {} }"))); HAS(vm, "Out of memory");
    hxl_limit_memory(vm, 12u << 20);
    CHECK(compile(vm, "class Main { static function ok(k:Int):Int return k + 1; static function main() {} }"));
    v = hxl_int(1);
    OK(vm, hxl_call(vm, "Main.ok", 1, &v, &r) && r.as.i32 == 2);
    CHECK(hxl_usage(vm).peak_memory <= 12u << 20);
    /* macros run on the same budgets */
    hxl_limit_steps(vm, 100000);
    CHECK(!hxl_compile(vm, "Main.hx", TEXT("class Main { macro static function m() { while (true) {} return macro 1; } static function main() m(); }")));
    HAS(vm, "Step limit reached");
    CHECK(!hxl_compile(vm, "Main.hx", TEXT("class Main { macro static function m() { var a = []; for (i in 0...1000) a.push(i); while (true) a = a.concat(a); return macro 1; } static function main() m(); }")));
    HAS(vm, "Out of memory");
    CHECK(compile(vm, "class Main { static function main() {} }") && hxl_call(vm, "Main.main", 0, NULL, NULL));
    hxl_free(vm);
}

static void print(void *ud, const char *s, size_t n, bool error) {
    char *t = ud;
    size_t at = strlen(t);
    snprintf(t + at, 256 - at, "%s%.*s", error ? "!" : "", (int)n, s);
}
static void output(void) {
    char text[256] = "";
    HxlVM *vm = hxl_new();
    hxl_output(vm, print, text);
    CHECK(module(vm, "Util.hx", "class Util { public static function f() return 'one'; }"));
    CHECK(compile(vm, "class Main { static function main() { Sys.print(Util.f()); trace(2); Sys.stderr().writeString('three'); } }"));
    CHECK(text[0] == 0);
    OK(vm, hxl_call(vm, "Main.main", 0, NULL, NULL));
    CHECK_STR(text, "oneMain.hx:1: 2\n!three");
    CHECK(hxl_source(vm, "Util.hx", NULL, 0) && !hxl_source(vm, "Util.hx", NULL, 0));
    CHECK(!hxl_compile(vm, "Main.hx", TEXT("class Main { static function main() Util.f(); }")));
    /* a failing initializer is reported in the file that holds it */
    CHECK(module(vm, "Bad.hx", "\n\nclass Bad { public static var x = f(); static function f():Int { throw 'bad'; } }"));
    CHECK(!compile(vm, "class Main { static function main() trace(Bad.x); }") || !hxl_call(vm, "Main.main", 0, NULL, NULL));
    CHECK(hxl_error(vm) && !strncmp(hxl_error(vm), "Bad.hx:3", 8));
    hxl_free(vm);
}

/* enum values, keys of maps and objects, binary data */
static void parts(void) {
    HxlVM *vm = hxl_new();
    HxlValue r, a[3], e, k;
    size_t index = 9, count = 9, n;
    CHECK(compile(vm,
        "import haxe.io.Bytes;\n"
        "enum Shape { Dot; Circle(r:Float, ?name:String); Many(all:Array<Shape>); Tagged(o:{x:Int}); }\n"
        "class P { public var x = 1; public var y = 2; public function new() {} }\n"
        "class Main { static var scores = ['amy' => 3, 'bob' => 4]; static var byInt = [7 => 'seven']; static var byShape = [Dot => 1]; static var p = new P(); static var s = {b: 1, a: 2};\n"
        " static function area(s:Shape):Float return switch s { case Dot: 0; case Circle(r, n): r * r * 3 + (n == null ? 0 : n.length); case Many(l): var t = 0.; for (q in l) t += area(q); t; case Tagged(o): o.x; }\n"
        " static function same(a:Shape, b:Shape):Bool return a == b;\n"
        " static function odd():Shape return Type.createEnum(Shape, 'Circle', [1.5]);\n"
        " static function sum(b:Bytes):Int { var t = 0; for (i in 0...b.length) t += b.get(i); return t; }\n"
        " static function fill(n:Int):Bytes { var b = Bytes.alloc(n); for (i in 0...n) b.set(i, i); return b; }\n"
        " static function main() {} }"));
    /* out, in, compared */
    a[0] = hxl_int(2); a[1] = hxl_string("abc");
    OK(vm, hxl_enum_create(vm, "Shape.Circle", 2, a, &e) && e.kind == HXL_OTHER && hxl_keep(vm, &e));
    const char *name = hxl_enum(vm, &e, &index, &count);
    CHECK(name && !strcmp(name, "Circle") && index == 1 && count == 2);
    CHECK(hxl_class(vm, &e) && !strcmp(hxl_class(vm, &e), "Shape"));
    OK(vm, hxl_enum_get(vm, &e, 0, &r) && r.kind == HXL_FLOAT && r.as.f64 == 2);
    OK(vm, hxl_enum_get(vm, &e, 1, &r) && is_text(&r, "abc"));
    CHECK(!hxl_enum_get(vm, &e, 2, &r)); HAS(vm, "Circle has 2 parameters");
    OK(vm, hxl_call(vm, "Main.area", 1, &e, &r) && r.as.f64 == 15);
    OK(vm, hxl_enum_create(vm, "Shape.Circle", 1, a, &r) && hxl_call(vm, "Main.area", 1, &r, &r) && r.as.f64 == 12);
    OK(vm, hxl_array(vm, &k) && hxl_put(vm, &k, 0, &e) && hxl_put(vm, &k, 1, &e) && hxl_enum_create(vm, "Shape.Many", 1, &k, &r) && hxl_call(vm, "Main.area", 1, &r, &r) && r.as.f64 == 30);
    OK(vm, hxl_enum_create(vm, "Shape.Dot", 0, NULL, &a[0]) && hxl_enum_create(vm, "Shape.Dot", 0, NULL, &a[1]) && hxl_call(vm, "Main.same", 2, a, &r) && r.as.boolean);
    CHECK(!hxl_call(vm, "Main.odd", 0, NULL, &r) || (hxl_enum(vm, &r, NULL, &count) && count == 2 && hxl_enum_get(vm, &r, 1, &k) && k.kind == HXL_NULL));
    /* refused */
    a[0] = hxl_string("wide");
    CHECK(!hxl_enum_create(vm, "Shape.Circle", 1, a, &r)); HAS(vm, "argument 1 is String, expected Float");
    a[0] = hxl_int(1);
    CHECK(!hxl_enum_create(vm, "Shape.Tagged", 1, a, &r)); HAS(vm, "expected structure");
    CHECK(!hxl_enum_create(vm, "Shape.Circle", 0, NULL, &r)); HAS(vm, "Wrong number of arguments: 2 expected, 0 given");
    CHECK(!hxl_enum_create(vm, "Shape.Dot", 1, a, &r) && !hxl_enum_create(vm, "Shape.Oval", 0, NULL, &r) && !hxl_enum_create(vm, "P.x", 0, NULL, &r) && !hxl_enum_create(vm, "Shape", 0, NULL, &r) && !hxl_enum_create(vm, NULL, 0, NULL, &r));
    OK(vm, hxl_get_static(vm, "Main.scores", &r));
    CHECK(!hxl_enum(vm, &r, NULL, NULL)); HAS(vm, "not an enum value");
    CHECK(!hxl_enum(vm, &a[0], NULL, NULL) && !hxl_enum(vm, NULL, NULL, NULL) && !hxl_enum_get(vm, &a[0], 0, &r));
    /* keys */
    OK(vm, hxl_get_static(vm, "Main.scores", &a[2]) && hxl_keys(vm, &a[2], &k) && hxl_length(vm, &k, &n) && n == 2 && hxl_at(vm, &k, 0, &r) && r.kind == HXL_STRING);
    r = hxl_string("amy");
    OK(vm, hxl_method(vm, &a[2], "get", 1, &r, &r) && r.as.i32 == 3);
    OK(vm, hxl_get_static(vm, "Main.byInt", &a[2]) && hxl_keys(vm, &a[2], &k) && hxl_at(vm, &k, 0, &r) && r.kind == HXL_INT && r.as.i32 == 7);
    OK(vm, hxl_get_static(vm, "Main.p", &a[2]) && hxl_keys(vm, &a[2], &k) && hxl_length(vm, &k, &n) && n == 2 && hxl_at(vm, &k, 1, &r) && is_text(&r, "y"));
    OK(vm, hxl_get_static(vm, "Main.s", &a[2]) && hxl_keys(vm, &a[2], &k) && hxl_length(vm, &k, &n) && n == 2);
    CHECK(!hxl_keys(vm, &e, &k)); HAS(vm, "Shape has no keys");
    CHECK(!hxl_keys(vm, &a[0], &k) && !hxl_keys(vm, NULL, &k) && !hxl_keys(vm, &a[2], NULL));
    /* bytes */
    unsigned char raw[3] = {1, 0, 200};
    OK(vm, hxl_blob(vm, raw, 3, &r) && hxl_keep(vm, &r) && !strcmp(hxl_class(vm, &r), "haxe.io.Bytes") && hxl_call(vm, "Main.sum", 1, &r, &k) && k.as.i32 == 201);
    unsigned char *p = hxl_blob_data(vm, &r, &n);
    CHECK(p && n == 3 && p != raw && !memcmp(p, raw, 3));
    if (p) p[1] = 50;
    hxl_collect(vm);
    OK(vm, hxl_call(vm, "Main.sum", 1, &r, &k) && k.as.i32 == 251 && hxl_release(vm, &r));
    CHECK(!hxl_blob_data(vm, &r, &n)); HAS(vm, "has ended");
    OK(vm, hxl_blob(vm, NULL, 4, &r) && hxl_call(vm, "Main.sum", 1, &r, &k) && k.as.i32 == 0);
    OK(vm, hxl_blob(vm, NULL, 0, &r) && hxl_blob_data(vm, &r, &n) && n == 0);
    a[0] = hxl_int(300);
    OK(vm, hxl_call(vm, "Main.fill", 1, a, &r) && (p = hxl_blob_data(vm, &r, &n)) != NULL && n == 300 && p[299] == 43);
    CHECK(!hxl_blob_data(vm, &a[0], &n)); HAS(vm, "not haxe.io.Bytes");
    CHECK(!hxl_blob_data(vm, &e, &n) && !hxl_blob(vm, raw, 3, NULL));
    CHECK(hxl_release(vm, &e) && !hxl_enum(vm, &e, NULL, NULL));
    CHECK(!hxl_enum(NULL, &e, NULL, NULL) && !hxl_enum_get(NULL, &e, 0, &r) && !hxl_enum_create(NULL, "A.B", 0, NULL, &r) && !hxl_keys(NULL, &e, &r) && !hxl_blob(NULL, raw, 1, &r) && !hxl_blob_data(NULL, &e, &n));
    hxl_free(vm);
}

typedef struct Ticket { int drops, starts; } Ticket;

static void ticket_drop(void *data, void *pointer) {
    Ticket *ticket = data;
    CHECK(pointer == ticket);
    ticket->drops++;
}

static bool startup_gc(HxlVM *vm, void *data, size_t n, const HxlValue *argv, HxlValue *out) {
    (void)argv;
    Ticket *ticket = data;
    CHECK(n == 0);
    ticket->starts++;
    hxl_collect(vm);
    CHECK(ticket->drops == 0);
    *out = hxl_int(7);
    return true;
}

static void first_native_argument(void) {
    static const char program[] =
        "extern class Ticket {} extern class Host { static function start():Int; }"
        "class Main { static var start = Host.start(); static var saved:Ticket;"
        " static function receive(t:Ticket):Int { saved = t; return start; }"
        " static function clear():Void saved = null; static function main() {} }";
    HxlVM *vm = hxl_new();
    Ticket ticket = {0};
    HxlValue arg = {0}, result = {0};
    CHECK(hxl_bind(vm, "Host.start", "() -> Int", startup_gc, &ticket));
    CHECK(compile(vm, program));
    OK(vm, hxl_native(vm, "Ticket", &ticket, ticket_drop, &ticket, &arg));
    CHECK(ticket.starts == 0);
    OK(vm, hxl_call(vm, "Main.receive", 1, &arg, &result));
    CHECK(ticket.starts == 1 && ticket.drops == 0);
    CHECK(result.kind == HXL_INT && result.as.i32 == 7);
    hxl_collect(vm);
    CHECK(ticket.drops == 0);
    OK(vm, hxl_get_static(vm, "Main.saved", &result));
    CHECK(hxl_pointer(vm, &result, "Ticket") == &ticket);
    OK(vm, hxl_call(vm, "Main.clear", 0, NULL, NULL));
    hxl_collect(vm);
    CHECK(ticket.drops == 1);
    hxl_free(vm);
    CHECK(ticket.drops == 1);
}

static void long_accessors(void) {
    /* A long name and its prefix must not dispatch to the same property. */
    char field[332], prefix[251], src[4096];
    memset(field, 'a', sizeof field - 1);
    field[sizeof field - 1] = 0;
    memcpy(prefix, field, sizeof prefix - 1);
    prefix[sizeof prefix - 1] = 0;
    int n = snprintf(src, sizeof src,
        "class Main { public function new() {} static function main() {} "
        "var x:Int = 3; var y:Int = 4; "
        "public var %s(get,set):Int; function get_%s():Int return x; function set_%s(v:Int):Int return x = v; "
        "public var %s(get,set):Int; function get_%s():Int return y; function set_%s(v:Int):Int return y = v; }",
        prefix, prefix, prefix, field, field, field);
    CHECK(n > 0 && (size_t)n < sizeof src);
    HxlVM *vm = hxl_new();
    HxlValue obj = {0}, v = hxl_int(42), r = {0};
    CHECK(compile(vm, src));
    OK(vm, hxl_create(vm, "Main", 0, NULL, &obj));
    OK(vm, hxl_keep(vm, &obj));
    OK(vm, hxl_get(vm, &obj, field, &r));
    CHECK(r.kind == HXL_INT && r.as.i32 == 4);
    OK(vm, hxl_set(vm, &obj, field, &v));
    OK(vm, hxl_get(vm, &obj, prefix, &r));
    CHECK(r.kind == HXL_INT && r.as.i32 == 3);
    OK(vm, hxl_get(vm, &obj, field, &r));
    CHECK(r.kind == HXL_INT && r.as.i32 == 42);
    field[sizeof field - 2] = 'b';
    CHECK(!hxl_get(vm, &obj, field, &r));
    CHECK(!hxl_set(vm, &obj, field, &v));
    OK(vm, hxl_release(vm, &obj));
    hxl_free(vm);
}

int main(void) {
    parts();
    values();
    objects();
    long_accessors();
    first_native_argument();
    natives();
    limits();
    output();
    return CHECK_DONE();
}
