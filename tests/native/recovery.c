/* What a failure leaves behind: Sys.exit and spent limits below host functions, threads that memory ran out for,
 * garbage in the way of a text, exceptions somebody has dealt with. recovery [number] runs one part. */
#include "vm.h"
#include "check.h"

#include <stdlib.h>

#define LOAD(vm, s) CHECK(hxl_compile(vm, "Main.hx", s, strlen(s)) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0))
#define BIG 4000000

static char *big;
static bool call(HxlVM *vm, const char *name) { return hxl_call(vm, name, 0, NULL, NULL); }
static bool with(HxlVM *vm, const char *name, int n) { HxlValue v = hxl_int(n); return hxl_call(vm, name, 1, &v, NULL); }
static int number(HxlVM *vm, const char *name) { HxlValue v = hxl_int(-1); CHECK(hxl_get_static(vm, name, &v)); return v.as.i32; }

static const char program[] =
    "import sys.thread.Thread;\n"
    "extern class Host { static function go(k:Int):Void; static function one(k:Int):Int; static function text():String; static function fail():Void; }\n"
    /* Scheduling is cooperative. The first toString hands control to the exiting worker. */
    "class T { public function new() {} public function toString():String { Main.n++; Thread.yield(); return 't'; } }\n"
    "class Main { static public var n = 0;\n"
    " static function boom():Void throw 'boom'; static function bump():Void n++; static function exit():Void Sys.exit(3);\n"
    " static function caught():Void { try Sys.exit(3) catch (e:Dynamic) n = 100; }\n"
    " static function go(k:Int):Void Host.go(k);\n"
    " static function one(k:Int):Void { try Host.one(k) catch (e:Dynamic) n = 100; n = 50; }\n"
    " static function thread():Void Thread.create(() -> n++);\n"
    " static function eat():Void { var a = []; while (true) a.push([1]); }\n"
    " static function wait():Void { Thread.create(eat); Thread.yield(); }\n"
    " static function print():Void { Thread.create(exit); Sys.println([new T(), new T(), new T()]); }\n"
    " static function garbage():Void for (i in 0...5) haxe.io.Bytes.alloc(100000);\n"
    " static function len(s:String):Int return s.length; static function big():Int return Host.text().length;\n"
    " static function thrown():Int { try Host.fail() catch (e:String) return e.length; return 0; }\n"
    " static function main() {} }";

static bool go(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)out;
    switch (a[0].as.i32) {
    case 0: CHECK(!call(vm, "Main.boom")); break;
    case 1: CHECK(!call(vm, "Main.exit") && !call(vm, "Main.bump")); break;
    case 2: CHECK(!call(vm, "Main.thread")); break;
    case 3: CHECK(!call(vm, "Main.boom") && !call(vm, "Main.eat")); break;
    default: CHECK(!call(vm, "Main.wait")); break;
    }
    return true;
}
static bool one(void *ud, int32_t k, int32_t *out) {
    CHECK(!call(ud, k < 2 ? "Main.exit" : "Main.eat"));
    *out = 5;
    return k % 2 == 0;
}
static bool text(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)vm; (void)ud; (void)argc; (void)a;
    *out = hxl_bytes(big, BIG);
    return true;
}
static bool fail(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)a; (void)out;
    HxlValue v = hxl_bytes(big, BIG);
    return hxl_throw(vm, &v);
}
static void quiet(void *ud, const char *s, size_t n, bool error) { (void)ud; (void)s; (void)n; (void)error; }
static HxlVM *fresh_sized(size_t initial) {
    HxlVM *vm = hxl_new();
    if (initial) CHECK(hxl_configure_stack(vm, initial, 0));
    hxl_output(vm, quiet, NULL);
    CHECK(hxl_bind(vm, "Host.go", NULL, go, NULL) && hxl_bind_i32(vm, "Host.one", one, vm) && hxl_bind(vm, "Host.text", NULL, text, NULL) && hxl_bind(vm, "Host.fail", NULL, fail, NULL));
    LOAD(vm, program);
    CHECK(call(vm, "Main.main"));
    return vm;
}
static HxlVM *fresh(void) { return fresh_sized(0); }
static void room(HxlVM *vm, size_t n) { hxl_limit_memory(vm, 0); hxl_collect(vm); hxl_limit_memory(vm, hxl_usage(vm).memory + n); }

/* hxl_exception speaks about the last call, not about one inside it. */
static void handled(void) {
    HxlVM *vm = fresh();
    HxlValue e;
    CHECK(with(vm, "Main.go", 0) && !hxl_exception(vm, &e));
    room(vm, 3000000);
    CHECK(!with(vm, "Main.go", 3) && !hxl_exception(vm, &e));
    hxl_free(vm);
}
static void left(void) {
    HxlVM *vm = fresh();
    CHECK(!call(vm, "Main.caught") && number(vm, "Main.n") == 0);
    CHECK(!with(vm, "Main.go", 1) && number(vm, "Main.n") == 0);
    CHECK(!with(vm, "Main.one", 0) && number(vm, "Main.n") == 0);
    CHECK(!with(vm, "Main.one", 1) && number(vm, "Main.n") == 0);
    room(vm, 3000000);
    CHECK(!with(vm, "Main.one", 2) && number(vm, "Main.n") == 0);
    CHECK(!with(vm, "Main.one", 3) && number(vm, "Main.n") == 0);
    hxl_limit_memory(vm, 0);
    CHECK(!call(vm, "Main.print") && number(vm, "Main.n") == 1);       /* the other two are not asked any more */
    CHECK(call(vm, "Main.bump") && number(vm, "Main.n") == 2);
    hxl_free(vm);
}
static void unfinished(void) {
    /* Force the former 2 MiB worker size to exercise partial creation
     * under the original budget, even with smaller default stacks. */
    HxlVM *vm = fresh_sized(2u << 20);
    double next = 0;
    room(vm, 1500000);      /* less than the stack of a thread */
    CHECK(!with(vm, "Main.go", 2));
    hxl_limit_memory(vm, 0);
    CHECK(hxl_events(vm, &next) && next < 0);
    room(vm, 8000000);
    CHECK(!with(vm, "Main.go", 4));       /* a thread dies on top of the call that waits */
    hxl_limit_memory(vm, 0);
    CHECK(hxl_events(vm, &next) && next < 0);
    hxl_free(vm);
}
static void start(void) {
    static const char threads[] = "class Main { static var x = { sys.thread.Thread.create(() -> while (true) Sys.sleep(1)); throw 'no'; 1; } static function f():Void {} }";
    static const char fails[] = "extern class Host { static function text():String; } class Main { static var x = Host.text(); static function f():String return 'a'; }";
    HxlVM *vm = fresh();
    HxlValue v;
    LOAD(vm, threads);
    for (int i = 0; i < 3; i++) CHECK(!call(vm, "Main.f") && !vm->threads);
    LOAD(vm, fails);
    room(vm, 3000000);
    CHECK(hxl_object(vm, &v) && hxl_object(vm, &v) && !call(vm, "Main.f"));
    CHECK(vm->scope == 0);
    hxl_limit_memory(vm, 0);
    CHECK(call(vm, "Main.f") && hxl_get_static(vm, "Main.x", &v) && v.as.string.length == BIG);
    hxl_free(vm);
}
static void garbage(void) {
    HxlVM *vm = fresh();
    HxlValue v = hxl_bytes(big, BIG), r;
    for (int i = 0; i < 9; i++) {
        room(vm, 5000000);
        for (int k = 0; k < i; k++) CHECK(call(vm, "Main.garbage"));
        CHECK(hxl_call(vm, "Main.len", 1, &v, &r) && r.as.i32 == BIG);
        room(vm, 5000000);
        for (int k = 0; k < i; k++) CHECK(call(vm, "Main.garbage"));
        CHECK(hxl_call(vm, "Main.big", 0, NULL, &r) && r.as.i32 == BIG);
        room(vm, 5000000);
        for (int k = 0; k < i; k++) CHECK(call(vm, "Main.garbage"));
        CHECK(hxl_call(vm, "Main.thrown", 0, NULL, &r) && r.as.i32 == BIG);
    }
    /* an array that has to grow */
    HxlValue list, n = hxl_int(1);
    CHECK(hxl_array(vm, &list) && hxl_keep(vm, &list));
    hxl_limit_memory(vm, 0);
    for (size_t i = 0; i < 65536; i++) if (!hxl_put(vm, &list, i, &n)) CHECK(false);
    room(vm, 1500000);
    CHECK(call(vm, "Main.garbage") && hxl_put(vm, &list, 65536, &n));
    hxl_free(vm);
}
/* What does not fit is given back at once. */
static void refused(void) {
    HxlVM *vm = fresh();
    for (int what = 0; what < 3; what++) for (int i = 0; i < 8; i++) {
        const size_t used = hxl_usage(vm).memory;
        vm->mem.fail_after = i;
        const bool ok = what == 0 ? hxl_source(vm, "A.hx", big, 100000) : what == 1 ? hxl_define(vm, "flag", "abc") : hxl_bind(vm, "A.b", "(Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int, Int) -> Void", go, NULL);
        vm->mem.fail_after = -1;
        if (ok) break;
        CHECK(hxl_usage(vm).memory <= used + 100);       /* room for one more entry may stay */
    }
    hxl_free(vm);
}
/* A program may come out of a blob of the one it replaces. */
static void replaced(void) {
    static const char next[] = "class Main { static function f():Void {} }";
    HxlVM *vm = hxl_new();
    HxlValue b;
    size_t n = 0;
    LOAD(vm, "class Main { static var b:haxe.io.Bytes; static function f():Void {} }");
    char *all = malloc(200000);
    if (!all) { CHECK(false); return; }
    memset(all, ' ', 200000);
    memcpy(all, next, sizeof next - 1);
    CHECK(hxl_blob(vm, all, 200000, &b) && hxl_keep(vm, &b) && call(vm, "Main.f") && hxl_scope(vm) == 0);
    free(all);
    const char *s = hxl_blob_data(vm, &b, &n);
    CHECK(s && hxl_compile(vm, "Main.hx", s, n) && call(vm, "Main.f"));
    hxl_free(vm);
}
/* An event that always throws leaves the others their turn. */
static void events(void) {
    static const char s[] = "class Main { static var ticks = 0; static var timers = 0; static function f():Void {\n"
        "haxe.MainLoop.add(() -> ticks++); haxe.MainLoop.add(() -> throw 'bad', 5); new haxe.Timer(0).run = () -> timers++; } }";
    HxlVM *vm = hxl_new();
    int failed = 0;
    LOAD(vm, s);
    CHECK(call(vm, "Main.f"));
    for (int i = 0; i < 10; i++) failed += !hxl_events(vm, NULL);
    CHECK(failed == 5 && number(vm, "Main.ticks") == 5 && number(vm, "Main.timers") == 5);
    hxl_free(vm);
}

int main(int argc, char **argv) {
    static void (*const parts[])(void) = {handled, left, unfinished, start, garbage, refused, replaced, events};
    const int only = argc > 1 ? atoi(argv[1]) : -1;
    if (!(big = malloc(BIG))) return 1;
    memset(big, 'x', BIG);
    for (int i = 0; i < 8; i++) if (only < 0 || only == i) parts[i]();
    free(big);
    return CHECK_DONE();
}
