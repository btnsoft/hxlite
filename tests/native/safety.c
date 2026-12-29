/* What an audit of the machine and the embedding interface once found broken. Public header and ISO C only.
   Most of it is about memory, so tests/native/guard.sh also runs this program under a checking allocator. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

static bool compile(HxlVM *vm, const char *s) {
    if (hxl_compile(vm, "Main.hx", s, strlen(s))) return true;
    fprintf(stderr, "%s\n", hxl_error(vm));
    return false;
}
static const char *error(HxlVM *vm) { return hxl_error(vm) ? hxl_error(vm) : ""; }

static void strings_for_a_constructor(void) {
    /* the collection at the start of a call close to the limit */
    HxlVM *vm = hxl_new();
    CHECK(compile(vm, "class P { var a:String; public function new(s:String) { a = s; } public function get():String return a; }"
        "class Main { static function f() {} static function main() new P('x').get(); }"));
    CHECK(hxl_call(vm, "Main.f", 0, NULL, NULL));
    hxl_limit_memory(vm, hxl_usage(vm).memory + 50000);
    static char s[2000];
    memset(s, 'A', sizeof s);
    HxlValue a = hxl_bytes(s, sizeof s), o, r;
    CHECK(hxl_create(vm, "P", 1, &a, &o));
    CHECK(hxl_method(vm, &o, "get", 0, NULL, &r) && r.kind == HXL_STRING && r.as.string.length == sizeof s && !memcmp(r.as.string.bytes, s, sizeof s));
    hxl_free(vm);
}

static bool bad(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)ud; (void)n; (void)a; (void)out; return hxl_fail(vm, "refused"); }
static bool mute(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)ud; (void)n; (void)a; (void)out; return hxl_fail(vm, NULL); }
static void errors_of_the_last_program(void) {
    HxlVM *vm = hxl_new();
    HxlValue r;
    CHECK(hxl_bind(vm, "Host.bad", "() -> Void", bad, NULL) && hxl_bind(vm, "Host.mute", "() -> Void", mute, NULL));
    CHECK(compile(vm, "class Main { static function f() throw 'one'; }"));
    CHECK(!hxl_call(vm, "Main.f", 0, NULL, NULL));
    CHECK(strstr(error(vm), "Main.hx:1"));
    CHECK(compile(vm, "extern class Host { static function bad():Void; static function mute():Void; }"
        "class Main { static function g() Host.bad(); static function h() Host.mute(); static function f() throw 'two'; static function st():Int return haxe.CallStack.exceptionStack().length; }"));
    CHECK(!hxl_call(vm, "Host.bad", 0, NULL, NULL));
    CHECK(strstr(error(vm), "refused") && !strstr(error(vm), "Main.hx"));
    CHECK(hxl_call(vm, "Main.st", 0, NULL, &r) && r.as.i32 == 0);
    CHECK(!hxl_call(vm, "Main.f", 0, NULL, NULL));
    CHECK(!hxl_call(vm, "Host.bad", 0, NULL, NULL));
    CHECK(!strstr(error(vm), "Main.hx"));         /* not the place of the one before */
    CHECK(!hxl_call(vm, "Host.mute", 0, NULL, NULL));
    CHECK(*error(vm));
    hxl_free(vm);
}

static bool count(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)vm; (void)ud;
    int32_t sum = 0;
    for (size_t i = 0; i < n; i++) if (a[i].kind == HXL_INT) sum += a[i].as.i32;
    *out = hxl_int((int32_t)n * 1000 + sum);
    return true;
}
static void many_arguments(void) {
    HxlVM *vm = hxl_new();
    HxlValue a[24], r;
    for (int i = 0; i < 24; i++) a[i] = hxl_int(i + 1);
    CHECK(hxl_bind(vm, "Host.big", NULL, count, NULL));
    CHECK(compile(vm, "extern class Host { static function big(?a:Int, ?b:Int, ?c:Int, ?d:Int, ?e:Int, ?f:Int, ?g:Int, ?h:Int, ?i:Int, ?j:Int, ?k:Int, ?l:Int,"
        " ?m:Int, ?n:Int, ?o:Int, ?p:Int, ?q:Int, ?r:Int, ?s:Int, ?t:Int, ?u:Int, ?v:Int, ?w:Int, ?x:Int):Int; }"
        "class Main { static function f() Host.big(); static function g():Int return Reflect.callMethod(null, Host.big, [for (i in 0...20) 1]);"
        " static function v():Int return Reflect.callMethod(null, Reflect.makeVarArgs((l:Array<Dynamic>) -> l.length), [for (i in 0...40) i]); }"));
    CHECK(hxl_call(vm, "Host.big", 1, a, &r) && r.as.i32 == 24001);
    CHECK(hxl_call(vm, "Host.big", 24, a, &r) && r.as.i32 == 24300);
    CHECK(hxl_call(vm, "Main.g", 0, NULL, &r) && r.as.i32 == 24020);
    CHECK(hxl_call(vm, "Main.v", 0, NULL, &r) && r.as.i32 == 40);
    hxl_free(vm);
}

static size_t seen;
static void collecting(void *ud, const char *s, size_t n, bool err) { (void)err; hxl_collect(ud); for (size_t i = 0; i < n; i++) seen += (unsigned char)s[i]; }
static int mode;
static void meddling(void *ud, const char *s, size_t n, bool err) {
    (void)s; (void)n; (void)err;
    static const char other[] = "class Main { static function main() {} }";
    if (mode == 0) hxl_free(ud);
    if (mode == 1) CHECK(!hxl_compile(ud, "Main.hx", other, sizeof other - 1));
    if (mode == 2) hxl_collect(ud);
}
static void output(void) {
    HxlVM *vm = hxl_new();
    hxl_output(vm, collecting, vm);
    CHECK(compile(vm, "class Main { static function main() { var n = 1; Sys.println(n + 'aaaaaaaaaaaaaaaaaaaaaaaa'); Sys.print([1, 2, 3]); } }"));
    CHECK(hxl_call(vm, "Main.main", 0, NULL, NULL));
    CHECK(seen == '1' + 24 * 'a' + '\n' + '[' + ']' + 2 * ',' + '1' + '2' + '3');
    hxl_free(vm);
    for (mode = 0; mode < 3; mode++) {
        vm = hxl_new();
        HxlValue r;
        hxl_output(vm, meddling, vm);
        CHECK(compile(vm, "class Main { macro static function m() { trace('x'); return macro 1; } static function f():Int return m() + 1; }"));
        hxl_output(vm, NULL, NULL);
        CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 2);
        hxl_free(vm);
    }
}

static void nesting(void) {
    static const char *const part[][4] = {{"#if ", "(", "a", ")"}, {"#if ", "!", "a", ""}, {"class Main { static function main() ", "@a ", "1; }", ""}, {"class Main { static function main() ", "(", "1", ")"}};
    static char s[200100];
    HxlVM *vm = hxl_new();
    for (int k = 0; k < 4; k++) {
        char *q = s + sprintf(s, "%s", part[k][0]);
        for (int i = 0; i < 40000; i++) q += sprintf(q, "%s", part[k][1]);
        q += sprintf(q, "%s", part[k][2]);
        for (int i = 0; i < 40000; i++) q += sprintf(q, "%s", part[k][3]);
        CHECK(!hxl_compile(vm, "Main.hx", s, (size_t)(q - s)));
        CHECK(strstr(error(vm), "nested too deeply"));
    }
    static const char *const wrong[] = {
        "class Main { static function main() { var a:Dynamic<\"x\"> = null; } }",
        "abstract Q(Int) { function k() switch [] { case 1: \"\"; case \"\": \"\"; } } class Main { static function main() {} }"};
    for (int i = 0; i < 2; i++) { CHECK(!hxl_compile(vm, "Main.hx", wrong[i], strlen(wrong[i]))); CHECK(*error(vm)); }
    hxl_free(vm);
}

static bool again(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) { (void)ud; (void)n; (void)a; (void)out; hxl_call(vm, "Main.grow", 0, NULL, NULL); return true; }
static void budgets(void) {
    HxlVM *vm = hxl_new();
    HxlValue r, s;
    CHECK(hxl_bind(vm, "Host.again", "() -> Void", again, NULL));
    CHECK(compile(vm, "extern class Host { static function again():Void; }"
        "class Main { static var s:String; static var o:Dynamic;"
        " static function outer() Host.again();"
        " static function grow() { var s = StringTools.rpad('', 'ab', 200000); [for (i in 0...100) s].join(','); }"
        " static function work():Int { var a = []; for (i in 0...100000) a.push(i); return a.length; }"
        " static function init() { o = {}; for (i in 0...3000) Reflect.setField(o, 'f' + i, i); }"
        " static function names() { var l = []; while (true) l.push(Reflect.fields(o)); }"
        " static function twice():Int { var b = haxe.io.Bytes.alloc(6000000); b = null; b = haxe.io.Bytes.alloc(6000000); return b.length; }"
        " static function far() { var a = [1]; a[0x7fffffff] = 1; }"
        " static function spin() { sys.thread.Thread.create(() -> { while (true) {} }); Sys.sleep(0.001); }"
        " static function sleep():Int { var n = 0; sys.thread.Thread.create(() -> n++); Sys.sleep(Math.NaN); return n; } }"));
    CHECK(hxl_call(vm, "Main.init", 0, NULL, NULL));
    hxl_collect(vm);
    const size_t base = hxl_usage(vm).memory;
    hxl_limit_memory(vm, base + (8u << 20));
    CHECK(hxl_call(vm, "Main.work", 0, NULL, &r) && r.as.i32 == 100000);
    for (int i = 0; i < 6; i++) {
        CHECK(!hxl_call(vm, i & 1 ? "Main.names" : "Main.outer", 0, NULL, NULL));
        CHECK(strstr(error(vm), "Out of memory"));
        hxl_collect(vm);
        CHECK(hxl_usage(vm).memory < base + 4096);       /* nothing stays behind */
        CHECK(hxl_call(vm, "Main.work", 0, NULL, &r) && r.as.i32 == 100000);
    }
    CHECK(hxl_call(vm, "Main.twice", 0, NULL, &r) && r.as.i32 == 6000000);
    CHECK(!hxl_call(vm, "Main.far", 0, NULL, NULL));
    CHECK(strstr(error(vm), "Out of memory"));
    /* garbage goes before the limit is reported */
    static char big[100000];
    memset(big, 'b', sizeof big);
    s = hxl_bytes(big, sizeof big);
    int done = 0;
    while (done < 300 && hxl_set_static(vm, "Main.s", &s)) done++;
    CHECK(done == 300);
    hxl_limit_memory(vm, 0);
    CHECK(hxl_call(vm, "Main.sleep", 0, NULL, &r) && r.as.i32 == 1);
    hxl_limit_steps(vm, 100000);
    CHECK(!hxl_call(vm, "Main.spin", 0, NULL, NULL));     /* also when a thread spends them */
    CHECK(strstr(error(vm), "Step limit reached"));
    hxl_free(vm);
}

static void forged_handles(void) {
    static const char *const text[] = {
        "var m:haxe.ds.StringMap<Int> = Type.createEmptyInstance(haxe.ds.StringMap); m.set('a', 1);",
        "var m:Dynamic = haxe.Unserializer.run('cy17:haxe.ds.StringMapg'); Std.string(m);",
        "var m = new haxe.ds.StringMap<Int>(); Reflect.setField(m, 'h', 5); m.exists('a');",
        "var b = new StringBuf(); Reflect.setField(b, 'b', 1234567); b.add('abc');",
        "var e = ~/a/; Reflect.setField(e, 'r', haxe.io.Bytes.ofString('aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa').getData()); e.match('a');",
        "var e = ~/a/; Reflect.setField(e, 'r', ~/b/); e.match('a');",
        "~/a/.matchSub('aaa', -100000);",
        "~/a/.matchSub('aaa', 2, 2147483647);"};
    HxlVM *vm = hxl_new();
    HxlValue r;
    char s[1024];
    for (size_t i = 0; i < sizeof text / sizeof *text; i++) {
        snprintf(s, sizeof s, "class Main { static function f():Bool { try { %s return false; } catch (e:Dynamic) return true; } }", text[i]);
        CHECK(compile(vm, s));
        CHECK(hxl_call(vm, "Main.f", 0, NULL, &r));      /* an exception at most */
        CHECK(r.kind == HXL_BOOL && (r.as.boolean || i == 7));
    }
    hxl_free(vm);
}

int main(void) {
    strings_for_a_constructor();
    errors_of_the_last_program();
    many_arguments();
    output();
    nesting();
    budgets();
    forged_handles();
    return CHECK_DONE();
}
