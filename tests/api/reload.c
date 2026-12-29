/* Replacing the program under a running host: the new one takes over completely or not at all. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

#define HAS(vm, text) has_error(vm, text, __LINE__)
static void has_error(HxlVM *vm, const char *text, int line) {
    const char *e = hxl_error(vm) ? hxl_error(vm) : "";
    check_count++;
    if (!strstr(e, text)) { check_failed++; fprintf(stderr, "line %d: \"%s\" is not in \"%s\"\n", line, text, e); }
}
#define OK(vm, x) do { check_count++; if (!(x)) { check_failed++; fprintf(stderr, "line %d: %s: %s\n", __LINE__, #x, hxl_error(vm) ? hxl_error(vm) : "wrong result"); } } while (0)

static bool reload(HxlVM *vm, const char *s, const HxlReload *how) { return hxl_reload(vm, "Main.hx", s, strlen(s), how); }
static int32_t number(HxlVM *vm, const char *f) {
    HxlValue r = {0};
    OK(vm, hxl_call(vm, f, 0, NULL, &r) && r.kind == HXL_INT);
    return r.as.i32;
}
static int drops;
static void drop(void *ud, void *p) { (void)ud; drops++; free(p); }
static bool body_new(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)a;
    int *p = malloc(sizeof *p);
    if (!p) return false;
    *p = 7;
    if (hxl_native(vm, "Body", p, drop, NULL, out)) return true;
    free(p);
    return false;
}
static bool body_get(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc;
    int *p = hxl_pointer(vm, &a[0], "Body");
    if (p) *out = hxl_int((*p)++);
    return p != NULL;
}

#define A "class Main { static var n = 0; static var x = 1.5; static function tick():Int { n += 1; return n; } static function main() {} }"
#define B "class Main { static var n = 100; static var x = 2.5; static function tick():Int { n += 10; return n; } static function main() {} }"

static void exchange(void) {
    HxlVM *vm = hxl_new();
    const char *const functions[] = {"Main.tick", "() -> Int"}, *const state[] = {"Main.n"};
    const HxlReload keep = {functions, 1, state, 1};
    OK(vm, reload(vm, A, &keep));          /* also the first program may come this way */
    CHECK(number(vm, "Main.tick") == 1 && number(vm, "Main.tick") == 2);
    HxlValue held, r;
    OK(vm, hxl_array(vm, &held) && hxl_keep(vm, &held));
    static const struct { const char *text, *error; } bad[] = {
        {"class Main { static function tick():Int { return", "PARSE"},
        {"class Main { static var n = 0; static function tick():Int return 'a'; static function main() {} }", "TYPE"},
        {"class Main { static var n = 0; static function main() {} }", "Main.tick"},
        {"class Main { static var n = 0; static function tick():Float return 1; static function main() {} }", "() -> Float"},
        {"class Main { static function tick():Int return 1; static function main() {} }", "no such variable"},
        {"class Main { static var n = 0.5; static function tick():Int return 1; static function main() {} }", "its type was Int and is now Float"},
        {"class Main { static var n = 0; static var m:Int = fail(); static function fail():Int throw 'early'; static function tick():Int return 1; static function main() {} }", "early"},
        {"class Main { static var n = 0; static var m:Int = fail(); static function fail():Int { Sys.exit(1); return 1; } static function tick():Int return 1; static function main() {} }", "Sys.exit"},
    };
    int32_t want = 2;
    for (int round = 0; round < 3; round++) for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(!reload(vm, bad[i].text, &keep)); HAS(vm, bad[i].error);
        CHECK(number(vm, "Main.tick") == ++want);
        size_t n;
        OK(vm, hxl_length(vm, &held, &n));
        OK(vm, hxl_get_static(vm, "Main.x", &r) && r.as.f64 == 1.5);
    }
    OK(vm, reload(vm, B, &keep));
    CHECK(number(vm, "Main.tick") == want + 10);
    OK(vm, hxl_get_static(vm, "Main.x", &r) && r.as.f64 == 2.5);
    size_t n;
    CHECK(!hxl_length(vm, &held, &n)); HAS(vm, "has ended");
    OK(vm, reload(vm, B, NULL));
    CHECK(number(vm, "Main.tick") == 110);
    hxl_free(vm);
}

#define TYPES \
    "import haxe.ds.StringMap; enum Kind { Plain; Boss(level:Int, next:Kind); } typedef Point = {x:Int, ?y:Float}; abstract Meters(Float) from Float to Float {}\n" \
    "interface Named { var name:String; } class Thing implements Named { public var name:String; public function new(n) name = n; }\n" \
    "class Unit extends Thing { public var hp = 10; public var friend:Thing; public var kind:Kind = Plain; public function new(n) super(n); }\n" \
    "extern class Body { function new():Void; function get():Int; }\n"
#define STATICS \
    " static var units:Array<Unit> = []; static var byName:Map<String, Unit> = new Map(); static var byUnit:Map<Unit, Int> = new Map(); static var ids:Map<Int, String> = new Map();" \
    " static var p:Point = null; static var m:Meters = 0; static var any:Dynamic = null; static var re:EReg = ~/a+/i; static var body:Body; static var again:Body; static var cls:Class<Thing> = null;" \
    " static var text:String = null; static var big:haxe.Int64 = 0; static var bytes:haxe.io.Bytes = null; static var list = new List<Int>(); static var kinds = new Map<Kind, Int>(); static var chain:Dynamic = null;\n"
#define CHECKS \
    " static function check():String { var o = []; o.push(units.length + units[0].name + units[0].hp + units[1].name); o.push('' + (units[0].friend == units[1]) + (units[1].friend == units[0]) + (byName['b'] == units[1]));" \
    " o.push('' + byUnit[units[1]] + byUnit.exists(units[0])); o.push([for (k in ids.keys()) k + ids[k]].join(',')); o.push(p.x + ':' + p.y); o.push('' + (m:Float)); o.push(Std.string(any)); o.push('' + re.match('xAA') + re.matched(0));" \
    " o.push('' + (body == again) + (body.get() >= 7)); o.push(Type.getClassName(cls)); o.push(text + text.length); o.push(haxe.Int64.toStr(big)); o.push(bytes.toHex()); o.push(list.join('+')); o.push('' + kinds[Plain] + kinds[Boss(1, Plain)]);" \
    " o.push(switch units[1].kind { case Boss(l, Plain): 'boss' + l; default: '?'; }); o.push('' + Std.isOfType(units[0], Thing) + Std.isOfType(units[0], Named) + (units[0].kind == Plain)); var d = 0; var c:Dynamic = chain; while (c != null) { d++; c = c.next; } o.push('' + d); return o.join(' '); }\n"
#define SETUP \
    " static function setup():Void { var a = new Unit('a'), b = new Unit('b'); a.hp = 3; a.friend = b; b.friend = a; b.kind = Boss(4, Plain); units = [a, b]; byName['a'] = a; byName['b'] = b; byUnit[b] = 5;" \
    " for (i in 0...40) ids[i * 7] = 'v' + i; for (i in 0...37) ids.remove(i * 7); p = {x: 1, y: 2.5}; m = 4.25; any = {k: ([1, 'z', null, true, 2.5]:Array<Dynamic>)}; body = new Body(); again = body; cls = Unit; text = 'çok 😀'; big = haxe.Int64.make(1, 2);" \
    " bytes = haxe.io.Bytes.ofString('hey'); list.add(1); list.add(2); kinds[Plain] = 1; kinds[Boss(1, Plain)] = 2; for (i in 0...100000) chain = {next: chain}; }\n"
static const char *const everything[] = {"Main.units", "Main.byName", "Main.byUnit", "Main.ids", "Main.p", "Main.m", "Main.any", "Main.re", "Main.body", "Main.again", "Main.cls", "Main.text", "Main.big", "Main.bytes", "Main.list", "Main.kinds", "Main.chain"};

static void state(void) {
    HxlVM *vm = hxl_new();
    const HxlReload all = {.state = everything, .state_count = sizeof everything / sizeof *everything};
    OK(vm, hxl_bind(vm, "Body.new", NULL, body_new, NULL) && hxl_bind(vm, "Body.get", NULL, body_get, NULL));
    OK(vm, reload(vm, TYPES "class Main {" STATICS SETUP CHECKS " static function main() {} }", &all));
    HxlValue r;
    char first[600];
    OK(vm, hxl_call(vm, "Main.setup", 0, NULL, NULL));
    OK(vm, hxl_call(vm, "Main.check", 0, NULL, &r) && r.kind == HXL_STRING);
    snprintf(first, sizeof first, "%.*s", (int)r.as.string.length, r.as.string.bytes);
    CHECK_STR(first, "2a3b truetruetrue 5false 273v39,266v38,259v37 1:2.5 4.25 {k: [1,z,null,true,2.5]} trueAA truetrue Unit çok 😀5 4294967298 686579 1+2 12 boss4 truetruetrue 100000");
    size_t before = 0;
    for (int i = 0; i < 20; i++) {
        /* another program around the same types, with their fields in another order */
        OK(vm, reload(vm, i % 2 ? TYPES "class Main {" STATICS CHECKS " static function main() {} }" : TYPES "class Extra { public static var pad = [1, 2]; } class Main { static var other = 3;" STATICS " static function f() return Extra.pad;" CHECKS " static function main() {} }", &all));
        OK(vm, hxl_call(vm, "Main.check", 0, NULL, &r) && r.kind == HXL_STRING && r.as.string.length == strlen(first) && !memcmp(r.as.string.bytes, first, strlen(first)));
        hxl_collect(vm);
        CHECK(drops == 0);
        if (i == 3) before = hxl_usage(vm).memory;
        if (i > 3 && i % 2) CHECK(hxl_usage(vm).memory < before + before / 20);
    }
    /* what does not fit any more */
    static const struct { const char *text, *state, *error; } bad[] = {
        {"class Unit { public var name:String; public function new() {} } class Main { static var units:Array<Unit> = []; static function main() {} }", "Main.units", "fields of Unit have changed"},
        {"class Main { static var p:{x:Int, y:Float} = null; static function main() {} }", "Main.p", "its type was"},
        {"typedef Point = {x:Int, y:Float}; class Main { static var p:Point = null; static function main() {} }", "Main.p", "with another definition"},
        {"abstract Meters(String) {} class Main { static var m:Meters; static function main() {} }", "Main.m", "with another definition"},
        {"class Main { static var any:Int; static function main() {} }", "Main.any", "its type was Dynamic"},
        {"enum Kind { Plain; Boss(level:String, next:Kind); } class Main { static var kinds = new Map<Kind, Int>(); static function main() {} }", "Main.kinds", "Kind.Boss has changed"},
        {"class Main { static var chain:Dynamic; static function main() {} }", "Main.nope", "no such variable"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        const HxlReload one = {.state = &bad[i].state, .state_count = 1};
        CHECK(!reload(vm, bad[i].text, &one)); HAS(vm, bad[i].error);
        OK(vm, hxl_call(vm, "Main.check", 0, NULL, &r) && r.as.string.length == strlen(first));
        CHECK(drops == 0);
    }
    /* the variable is left behind: the object ends with its program, once */
    OK(vm, reload(vm, A, NULL));
    CHECK(drops == 1);
    OK(vm, reload(vm, "class Main { static var f:Dynamic = null; static function put():Void f = () -> 1; static function main() {} }", NULL));
    const char *f = "Main.f";
    const HxlReload one = {.state = &f, .state_count = 1};
    OK(vm, hxl_call(vm, "Main.put", 0, NULL, NULL));
    CHECK(!reload(vm, "class Main { static var f:Dynamic = null; static function main() {} }", &one)); HAS(vm, "holds a function");
    /* a file would mean another one, or none, afterwards */
    OK(vm, reload(vm, "class Main { static var f:Dynamic = null; static function put():Void f = Sys.stdout(); static function main() {} }", NULL));
    OK(vm, hxl_call(vm, "Main.put", 0, NULL, NULL));
    CHECK(!reload(vm, "class Main { static var f:Dynamic = null; static function main() Sys.stdout(); }", &one)); HAS(vm, "belongs to the running program");
    hxl_free(vm);
    CHECK(drops == 1);
}

/* a host function that tries to replace the program it is called from */
static bool nested(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)argc; (void)a;
    ++*(int *)ud;
    *out = hxl_bool(reload(vm, A, NULL));
    return true;
}
static void limits(void) {
    HxlVM *vm = hxl_new();
    /* Exercise the original eager standard library footprint. The lean
       program now fits into the upper part of the pressure sweep below. */
    OK(vm, hxl_define(vm, "hxl_preload_std", "1"));
    int calls = 0;
    const char *const state[] = {"Main.n"};
    const HxlReload keep = {.state = state, .state_count = 1};
    OK(vm, hxl_bind(vm, "Host.nested", NULL, nested, &calls));
    OK(vm, reload(vm, "extern class Host { static function nested():Bool; } class Main { static var n = 1; static function run():Bool return Host.nested(); static function tick():Int return ++n; static function main() {} }", &keep));
    HxlValue r;
    OK(vm, hxl_call(vm, "Main.run", 0, NULL, &r) && !r.as.boolean && calls == 1);
    CHECK(number(vm, "Main.tick") == 2);
    /* a start that never ends, one that eats everything */
    hxl_limit_steps(vm, 50000);
    CHECK(!reload(vm, "class Main { static var n = 0; static var m = f(); static function f():Int { while (true) {} return 1; } static function main() {} }", &keep)); HAS(vm, "Step limit");
    CHECK(number(vm, "Main.tick") == 3);
    hxl_limit_memory(vm, hxl_usage(vm).memory + (20u << 20));
    CHECK(!reload(vm, "class Main { static var n = 0; static var m = f(); static function f():Int { var a = []; for (i in 0...1000) a.push(i); while (true) a = a.concat(a); return 1; } static function main() {} }", &keep)); HAS(vm, "Out of memory");
    CHECK(number(vm, "Main.tick") == 4);
    /* no room for two programs: the old one goes on */
    size_t used = hxl_usage(vm).memory;
    for (size_t room = 1000; room < 1500000; room = room * 3 / 2) {
        hxl_limit_memory(vm, used + room);
        if (reload(vm, B, &keep)) { check_failed++; fprintf(stderr, "a program needs %zu bytes\n", room); break; }
        HAS(vm, "Out of memory");
        hxl_limit_memory(vm, 0);
        CHECK(hxl_usage(vm).memory < used + 1000);
    }
    CHECK(number(vm, "Main.tick") == 5);
    hxl_limit_memory(vm, used + (40u << 20));
    OK(vm, reload(vm, B, &keep));
    CHECK(number(vm, "Main.tick") == 15);
    CHECK(hxl_usage(vm).peak_memory <= used + (40u << 20));
    CHECK(!hxl_reload(NULL, "Main.hx", A, 3, NULL));
    CHECK(!hxl_reload(vm, NULL, A, 3, NULL) && !reload(vm, A, &(HxlReload){.state_count = 1}));
    CHECK(number(vm, "Main.tick") == 25);
    hxl_free(vm);
}

/* The eval reflection API preserves the supplied argument vector. */
static void reflected_enum(void) {
    const char *src =
        "enum Item { Key(id:Int); } class Main {"
        " static var item:Item;"
        " static function init() item = Type.createEnum(Item, 'Key', [1, 2, 3]);"
        " static function last():Int return Type.enumParameters(item)[2];"
        " static function main() {} }";
    const char *names[] = {"Main.item"};
    HxlReload how = {.state = names, .state_count = 1};
    HxlVM *vm = hxl_new();
    OK(vm, reload(vm, src, &how));
    OK(vm, hxl_call(vm, "Main.init", 0, NULL, NULL));
    CHECK(number(vm, "Main.last") == 3);
    OK(vm, reload(vm, src, &how));
    CHECK(number(vm, "Main.last") == 3);
    hxl_free(vm);
}

int main(void) {
    reflected_enum();
    exchange();
    state();
    limits();
    return CHECK_DONE();
}
