/* Every allocation of every operation fails once. The operation reports it and the machine goes on. */
#include "vm.h"
#include "check.h"

#include <stdlib.h>

static int alive;
static void drop(void *ud, void *p) { (void)ud; (void)p; alive--; }
static bool make(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc; (void)a;
    if (!hxl_native(vm, "Thing", &alive, drop, NULL, out)) return false;
    alive++;
    return true;
}
static bool back(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)argc;
    HxlValue list, v = hxl_string("from the host"), r;
    return hxl_array(vm, &list) && hxl_put(vm, &list, 0, &v) && hxl_apply(vm, &a[0], 1, &list, &r) && (*out = r, true);
}
static const char program[] =
    "extern class Thing { function new():Void; } extern class Host { static function back(f:Array<String>->String):String; }\n"
    "class P { public var name:String; public var n:Int = 1; public var o:Dynamic; public var twice(get, never):Int; function get_twice() return n * 2; public function new(name:String) this.name = name; public function say(s:String):String return name + s; }\n"
    "enum Kind { One; Two(n:Int, s:String); }\n"
    "class Main { static var n = 3; static var all:Array<P> = [new P('a')]; static var map = new Map<String, Thing>(); static var text = 'x';\n"
    " static function echo(s:String):String return s + '!'; static function through(s:String):String { map[s] = new Thing(); return Host.back(a -> a[0] + s); }\n"
    " static function boom():Void throw 'boom'; static var bytes = haxe.io.Bytes.alloc(2); static var kind = Two(1, 'b'); static function check():Int return n + all.length; static function p():P return all[0]; static function main() {} }";
static const char *const state[] = {"Main.n", "Main.all", "Main.map", "Main.text"};

enum { CALL, THROUGH, BOOM, ARRAY, STRUCTURE, CREATE, GET, SET, PROPERTY, METHOD, BOUND, STATICS, SOURCE, BIND, ENUM, KEYS, BLOB, RELOAD, BROKEN, OPERATIONS };

static bool operate(HxlVM *vm, int what) {
    HxlValue r, o, s = hxl_string("some text"), n = hxl_int(4);
    const HxlReload how = {.state = state, .state_count = 4};
    switch (what) {
    case CALL: return hxl_call(vm, "Main.echo", 1, &s, &r) && r.as.string.length == 10;
    case THROUGH: return hxl_call(vm, "Main.through", 1, &s, &r) && r.as.string.length == 22;
    case BOOM: return !hxl_call(vm, "Main.boom", 0, NULL, NULL) && !strstr(hxl_error(vm), "MEMORY");
    case ARRAY:
        if (!hxl_array(vm, &o)) return false;
        for (size_t i = 0; i < 40; i++) if (!hxl_put(vm, &o, i, i % 2 ? &s : &n) || !hxl_at(vm, &o, i, &r)) return false;
        return true;
    case STRUCTURE: return hxl_object(vm, &o) && hxl_set(vm, &o, "a_new_name", &s) && hxl_set(vm, &o, "b", &n) && hxl_get(vm, &o, "a_new_name", &r) && !hxl_get(vm, &o, "never_heard_of", &r) && !strstr(hxl_error(vm), "MEMORY");
    case CREATE: return hxl_create(vm, "P", 1, &s, &o) && hxl_get(vm, &o, "name", &r);
    case GET: return hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_get(vm, &o, "n", &r) && r.as.i32 == 1;
    case SET: return hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_set(vm, &o, "o", &s) && hxl_set(vm, &o, "o", &o);
    case PROPERTY: return hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_get(vm, &o, "twice", &r) && r.as.i32 == 2;
    case METHOD: return hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_method(vm, &o, "say", 1, &s, &r) && r.as.string.length == 10;
    case BOUND: return hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_get(vm, &o, "say", &r) && hxl_apply(vm, &r, 1, &s, &o);
    case STATICS: return hxl_set_static(vm, "Main.text", &s) && hxl_get_static(vm, "Main.text", &r) && hxl_get_static(vm, "Main.all", &r);
    case SOURCE: return hxl_source(vm, "Extra.hx", "class Extra {}", 14) && hxl_source(vm, "Extra.hx", NULL, 0);
    case BIND: return hxl_bind(vm, "Host.unused", "(Int) -> Int", back, NULL) && hxl_bind(vm, "Host.unused", NULL, back, NULL);
    case ENUM: {
        HxlValue two[2] = {n, s};
        return hxl_enum_create(vm, "Kind.Two", 2, two, &o) && hxl_enum_get(vm, &o, 1, &r) && r.as.string.length == 9 && hxl_enum_create(vm, "Kind.One", 0, NULL, &o);
    }
    case KEYS: return hxl_get_static(vm, "Main.map", &o) && hxl_keys(vm, &o, &r) && hxl_call(vm, "Main.p", 0, NULL, &o) && hxl_keys(vm, &o, &r);
    case BLOB: return hxl_blob(vm, "abc", 3, &o) && hxl_blob_data(vm, &o, NULL);
    case RELOAD: return hxl_reload(vm, "Main.hx", program, sizeof program - 1, &how);
    default: return !hxl_reload(vm, "Main.hx", "class Main { static var n:Int = 'x'; static function main() {} }", 64, &how) && !strstr(hxl_error(vm), "MEMORY");
    }
}

int main(int argc, char **argv) {
    const long every = argc > 1 ? atol(argv[1]) : 41;       /* 1 tries each allocation of a reload, too */
    HxlVM *vm = hxl_new();
    CHECK(hxl_bind(vm, "Thing.new", NULL, make, NULL) && hxl_bind(vm, "Host.back", NULL, back, NULL));
    CHECK(hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    long failures = 0;
    for (int what = 0; what < OPERATIONS; what++) {
        CHECK(operate(vm, what));
        for (long n = 0;; n += what >= RELOAD ? every : 1) {
            vm->mem.fail_after = n;
            const bool ok = operate(vm, what);
            vm->mem.fail_after = -1;
            HxlValue r;
            if (!hxl_call(vm, "Main.check", 0, NULL, &r) || r.as.i32 != 4) { CHECK(false); fprintf(stderr, "operation %d, allocation %ld: %s\n", what, n, hxl_error(vm)); return 1; }
            if (ok) break;          /* this many allocations are enough */
            failures++;
        }
        CHECK(operate(vm, what));
        CHECK(vm->busy == 0 && vm->mem.oom == NULL && vm->nframes == 0 && vm->ntemps == 0);
    }
    printf("%ld failed allocations\n", failures);
    CHECK(failures > 60);
    hxl_free(vm);
    CHECK(alive == 0);
    return CHECK_DONE();
}
