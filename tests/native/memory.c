#include "run.h"

static const char *const work =
    "enum T { Leaf; Node(l:T, v:Int, r:T); }"
    "class P { public var next:P; public var id:Int; public function new(i) id = i; }"
    "class Main {"
    " static function add(t:T, v:Int):T return switch t { case Leaf: Node(Leaf, v, Leaf); case Node(l, x, r): v < x ? Node(add(l, v), x, r) : Node(l, x, add(r, v)); }"
    " static function sum(t:T):Int return switch t { case Leaf: 0; case Node(l, x, r): sum(l) + x + sum(r); }"
    " static function main() {"
    "  var t = Leaf; for (i in 0...60) t = add(t, (i * 37) % 61);"
    "  var m = new Map<String, Array<Int>>(); for (i in 0...40) m.set('k' + i, [i, i * 2]);"
    "  var a = new P(1); var b = new P(2); a.next = b; b.next = a;"
    "  var s = 0; for (k => v in m) s += v[1];"
    "  var f = [for (i in 0...20) (x:Int) -> x + i]; for (g in f) s += g(1);"
    "  try { throw {x: s}; } catch (e:Dynamic) s += e.x;"
    "  Sys.print(sum(t) + ' ' + s + ' ' + a.next.next.id + ' ' + [for (i in 0...3) '$i'].join('-'));"
    " } }";
static const char *const expect = "1806 3540 1 0-1-2";

int main(void) {
    HxlVM *vm = hxl_new();
    /* Copying a map also duplicates the storage outside its object header. */
    static const char map[] =
        "class Main { static var m = new Map<Int,Int>(); static var copy:Map<Int,Int>;"
        " static function main() for (i in 0...512) m.set(i,i);"
        " static function clone():Void copy = m.copy(); }";
    CHECK(hxl_compile(vm, "Main.hx", map, sizeof map - 1));
    CHECK(hxl_call(vm, "Main.main", 0, NULL, NULL));
    hxl_collect(vm);
    size_t used = vm->bytes;
    CHECK(hxl_call(vm, "Main.clone", 0, NULL, NULL));
    CHECK(vm->bytes >= used + 512 * sizeof(MapEnt));
    CHECK_STR(run(vm, work), expect);

    /* collect at every safe point */
    vm->gc_stress = true;
    CHECK_STR(run(vm, work), expect);
    CHECK(vm->gcs > 100);
    /* values of an enum that no code names */
    CHECK_STR(run(vm, "enum G { C; D(x:Int); E; } class Main { static function main() { var a = Type.allEnums(G); a = null; var s = ''; for (i in 0...9) s += i; Sys.print(Type.allEnums(G).join(' ') + s); } }"), "C E012345678");
    vm->gc_stress = false;

    /* garbage, cycles included, does not accumulate */
    CHECK_STR(run(vm, "class N { public var o:N; public var d:Array<Int>; public function new() d = [1, 2, 3]; }"
                      "class Main { static function main() { for (i in 0...200000) { var a = new N(); var b = new N(); a.o = b; b.o = a; } Sys.print('ok'); } }"), "ok");
    CHECK(vm->mem.used < 64u << 20);

    /* repeated compilation reaches a steady size */
    run(vm, work);
    size_t before = vm->mem.used;
    for (int i = 0; i < 5; i++) run(vm, work);
    CHECK(vm->mem.used <= before + 4096);
    hxl_free(vm);

    /* a failure at any allocation leaves a usable machine */
    long limit = 0;
    vm = hxl_new();
    for (long n = 0; n < 200000; n = n < 40 ? n + 1 : n + n / 9) {
        run_reset(vm);
        vm->mem.fail_after = n;
        bool ok = hxl_build(vm, "Main.hx", work, strlen(work), NULL) && hxl_main(vm);
        bool hit = vm->mem.fail_after < 0 || vm->mem.fail_after == 0;
        vm->mem.fail_after = -1;
        if (ok) { CHECK_STR(run_out, expect); limit = n; if (!hit) break; }
        else CHECK(strstr(hxl_error(vm), "Out of memory") != NULL);
        if (!ok && n % 5 == 0) CHECK_STR(run(vm, work), expect);
    }
    CHECK(limit > 40);
    CHECK_STR(run(vm, work), expect);

    /* a fixed budget */
    vm->mem.limit = vm->mem.used + (8u << 20);
    const char *r = run(vm, "class Main { static function main() { var a = []; while (true) a.push('x' + a.length); } }");
    CHECK(strstr(r, "Out of memory") != NULL);
    CHECK(vm->mem.used + vm->mem.idle <= vm->mem.limit);          /* blocks kept for later count as well */
    vm->mem.limit = 0;
    CHECK_STR(run(vm, work), expect);
    hxl_free(vm);
    return CHECK_DONE();
}
