/* Costs a host sees: compiling, reloading, calls in both directions. Prints "name microseconds". */
#include "libhxl.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}
static bool add(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)vm; (void)ud; (void)argc;
    *out = hxl_int(a[0].as.i32 + 1);
    return true;
}
#define CALLS 200000
static const char script[] =
    "extern class Host { static function add(n:Int):Int; }\n"
    "class Main { static var n = 0; static function empty():Void {} static function inc(k:Int):Int return k + 1; static function len(s:String):Int return s.length;\n"
    " static function self(k:Int):Int { var s = 0; for (i in 0...k) s = inc(s); return s; } static function host(k:Int):Int { var s = 0; for (i in 0...k) s = Host.add(s); return s; }\n"
    " static function list():Array<Int> return [1, 2, 3]; static function main() {} }\n";

static int failed(HxlVM *vm) { fprintf(stderr, "%s\n", hxl_error(vm)); return 1; }

int main(void) {
    HxlVM *vm = hxl_new();
    HxlValue v = hxl_int(1), s = hxl_string("sixteen letters."), k = hxl_int(CALLS), r;
    if (!hxl_bind(vm, "Host.add", NULL, add, NULL)) return failed(vm);
    double t = now();
    for (int i = 0; i < 20; i++) if (!hxl_compile(vm, "Main.hx", script, sizeof script - 1)) return failed(vm);
    printf("compile %.4f\n", (now() - t) / 20);
    if (!hxl_call(vm, "Main.empty", 0, NULL, NULL)) return failed(vm);
    static const char *const state[] = {"Main.n"};
    t = now();
    for (int i = 0; i < 20; i++) if (!hxl_reload(vm, "Main.hx", script, sizeof script - 1, &(HxlReload){.state = state, .state_count = 1})) return failed(vm);
    printf("reload %.4f\n", (now() - t) / 20);
    t = now();
    for (int i = 0; i < CALLS; i++) if (!hxl_call(vm, "Main.empty", 0, NULL, NULL)) return failed(vm);
    printf("c_to_hxl_empty %.4f\n", (now() - t) / CALLS);
    t = now();
    for (int i = 0; i < CALLS; i++) if (!hxl_call(vm, "Main.inc", 1, &v, &r)) return failed(vm);
    printf("c_to_hxl_int %.4f\n", (now() - t) / CALLS);
    t = now();
    for (int i = 0; i < CALLS; i++) if (!hxl_call(vm, "Main.len", 1, &s, &r)) return failed(vm);
    printf("c_to_hxl_string %.4f\n", (now() - t) / CALLS);
    t = now();
    for (int i = 0; i < CALLS; i++) if (!hxl_call(vm, "Main.list", 0, NULL, &r)) return failed(vm);
    printf("c_to_hxl_array_result %.4f\n", (now() - t) / CALLS);
    t = now();
    if (!hxl_call(vm, "Main.host", 1, &k, &r) || r.as.i32 != CALLS) return failed(vm);
    printf("hxl_to_c %.4f\n", (now() - t) / CALLS);
    t = now();
    if (!hxl_call(vm, "Main.self", 1, &k, &r) || r.as.i32 != CALLS) return failed(vm);
    printf("hxl_to_hxl %.4f\n", (now() - t) / CALLS);
    hxl_free(vm);
    return 0;
}
