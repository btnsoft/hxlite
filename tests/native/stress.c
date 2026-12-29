/* A long life: many calls in both directions, many programs in one machine, failures in between.
 * stress [calls] [programs]; without arguments a short run for the test suite. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

static int32_t next_number = 0;
static bool number(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)vm; (void)ud; (void)argc;
    next_number += a[0].as.i32;
    *out = hxl_int(next_number);
    return true;
}
static int alive = 0;
static void drop(void *ud, void *p) { (void)ud; (void)p; alive--; }
static bool thing_new(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)a;
    if (!hxl_native(vm, "Thing", &alive, drop, NULL, out)) return false;
    alive++;
    return true;
}
static char *program(char *b, size_t cap, int i) {
    static const char *const bad[] = {"var q:Int = 'x';", "throw;", "var a = undefinedName;", "}"};
    snprintf(b, cap,
        "extern class Host { static function number(n:Int):Int; } extern class Thing { function new():Void; }\n"
        "enum E%d { A; B(n:Int); } class P%d { public var v = %d; public function new() {} }\n"
        "class Main { static var count = 0; static var kept:Array<Thing> = []; static var names = new Map<String, Int>();\n"
        " static function step(d:Int, s:String, x:Float):Float { count += d; var p = new P%d(); names['k' + (count & 63)] = p.v; if ((count & 1023) == 0) kept = [new Thing()]; return Host.number(1) - x + s.length; }\n"
        " static function fail(n:Int):Void { var a = [for (i in 0...n) 'x' + i]; throw a; }\n"
        " static function get():Int { %s return count; } static function main() {} }\n",
        i % 7, i, i, i, i % 5 == 4 ? bad[i / 5 % 4] : "");
    return b;
}

int main(int argc, char **argv) {
    const int calls = argc > 1 ? atoi(argv[1]) : 60000, programs = argc > 2 ? atoi(argv[2]) : 60;
    const int per = calls / programs > 0 ? calls / programs : 1;
    static const char *const functions[] = {"Main.step", "(Int, String, Float) -> Float"};
    static const char *const state[] = {"Main.count", "Main.kept", "Main.names"};
    const HxlReload how = {functions, 1, state, 3};
    char text[2000];
    HxlVM *vm = hxl_new();
    hxl_limit_memory(vm, 96u << 20);
    hxl_limit_steps(vm, 1000000);
    CHECK(hxl_bind(vm, "Host.number", "(Int) -> Int", number, NULL) && hxl_bind(vm, "Thing.new", NULL, thing_new, NULL));
    size_t warm = 0, highest = 0;
    int32_t count = 0;
    int refused = 0, thrown = 0;
    HxlValue r;
    for (int i = 0; i < programs; i++) {
        program(text, sizeof text, i);
        const bool good = i % 5 != 4;
        if (hxl_reload(vm, "Main.hx", text, strlen(text), &how) != good) {
            fprintf(stderr, "program %d: %s\n", i, good ? hxl_error(vm) : "accepted");
            CHECK(false);
            break;
        }
        refused += !good;
        for (int k = 0; k < per; k++) {
            HxlValue a[3] = {hxl_int(1), hxl_string("four"), hxl_float(next_number + 1)};
            if (!hxl_call(vm, "Main.step", 3, a, &r) || r.kind != HXL_FLOAT || r.as.f64 != 4) { fprintf(stderr, "call %d: %s\n", k, hxl_error(vm) ? hxl_error(vm) : "wrong result"); CHECK(false); break; }
            count++;
            if (k % 97 == 0) {
                a[0] = hxl_int(k % 200);
                thrown += !hxl_call(vm, "Main.fail", 1, a, &r);
            }
        }
        CHECK(hxl_call(vm, "Main.get", 0, NULL, &r) && r.as.i32 == count);
        hxl_collect(vm);
        const size_t now = hxl_usage(vm).memory;
        if (i == programs / 10 + 5) warm = now;
        if (i > programs / 10 + 5 && now > highest) highest = now;
        CHECK(alive >= 0 && alive <= 1);
    }
    CHECK(thrown > 0 && refused == programs / 5);
    CHECK(!warm || highest < warm + warm / 50);
    const HxlUsage u = hxl_usage(vm);
    CHECK(u.references == 0);
    printf("%d calls in both directions, %d programs (%d refused), %d exceptions; bytes after collection: warm %zu, highest %zu, end %zu, peak %zu\n",
           (int)count, programs, refused, thrown, warm, highest, u.memory, u.peak_memory);
    hxl_free(vm);
    CHECK(alive == 0);
    /* machines come and go as well */
    for (int i = 0; i < programs; i++) {
        vm = hxl_new();
        program(text, sizeof text, i);
        CHECK(vm && hxl_bind(vm, "Host.number", NULL, number, NULL) && hxl_bind(vm, "Thing.new", NULL, thing_new, NULL));
        CHECK(hxl_compile(vm, "Main.hx", text, strlen(text)) == (i % 5 != 4));
        hxl_free(vm);
    }
    return CHECK_DONE();
}
