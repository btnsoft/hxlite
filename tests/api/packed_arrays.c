/* Scalar storage must survive collection, aliasing, a failed widening and a reload. */
#include "libhxl.h"
#include "check.h"

static const char code[] =
    "class Main {"
    " static var a:Array<Dynamic> = [];"
    " static var b:Array<Bool> = [];"
    " static function fill() { for (i in 0...4096) { a.push(i-5); b.push(i%2==0); } }"
    " static function change():Bool {"
    "  var x = a.slice(2,5); var y = a.copy(); var z = b.concat(b);"
    "  var alias = a; a[9] = b; a[4101] = 3; b[42] = false;"
    "  return x.join(',') == '-3,-2,-1' && y[9] == 4 && z[4096] && !z[4097]"
    "   && alias[9] == b && a[4100] == null && !alias[9][42] && b.lastIndexOf(true) == 4094;"
    " }"
    " static function edit():Bool {"
    "  var x = b.splice(3,3); b.reverse(); b.insert(0,true);"
    "  return x.join(',')=='false,true,false' && b.shift() && b.pop() && b.length==4092;"
    " }"
    " static function main() {}"
    "}";

int main(void) {
    HxlVM *vm = hxl_new();
    HxlValue a, v, i = hxl_int(-42), f = hxl_float(2.5);
    const char *state[] = {"Main.a", "Main.b"};
    HxlReload how = {.state = state, .state_count = 2};
    CHECK(vm && hxl_compile(vm, "Main.hx", code, sizeof code - 1));
    if (check_failed)
        return CHECK_DONE();
    CHECK(hxl_call(vm, "Main.fill", 0, NULL, NULL));
    CHECK(hxl_get_static(vm, "Main.a", &a) && hxl_keep(vm, &a));
    hxl_collect(vm);
    hxl_limit_memory(vm, hxl_usage(vm).memory + 64);
    CHECK(hxl_put(vm, &a, 4095, &i));
    CHECK(!hxl_put(vm, &a, 2, &f));
    CHECK(hxl_at(vm, &a, 2, &v) && v.kind == HXL_INT && v.as.i32 == -3);
    hxl_limit_memory(vm, 0);
    CHECK(hxl_reload(vm, "Main.hx", code, sizeof code - 1, &how));
    hxl_collect(vm);
    CHECK(hxl_get_static(vm, "Main.a", &a) && hxl_keep(vm, &a));
    CHECK(hxl_at(vm, &a, 4095, &v) && v.kind == HXL_INT && v.as.i32 == -42);
    CHECK(hxl_call(vm, "Main.change", 0, NULL, &v) && v.as.boolean);
    hxl_collect(vm);
    CHECK(hxl_call(vm, "Main.edit", 0, NULL, &v) && v.as.boolean);
    CHECK(hxl_get_static(vm, "Main.b", &a) && hxl_put(vm, &a, 100, &f));
    CHECK(hxl_at(vm, &a, 100, &v) && v.kind == HXL_FLOAT && v.as.f64 == 2.5);
    hxl_free(vm);
    return CHECK_DONE();
}
