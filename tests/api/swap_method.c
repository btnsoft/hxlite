/* A static method replaced through Reflect.setField: calls from the program and from the host reach the new
 * value, the collector keeps it, functions made before stay the old ones, a reload brings the method back. */
#include "libhxl.h"
#include "check.h"

static const char source[] =
    "class Tool {\n"
    "  public static function f(a:Int):Int return a * 2;\n"
    "}\n"
    "class Main {\n"
    "  static var before:Int->Int;\n"
    "  static function swap(n:Int):Int {\n"
    "    if (before == null) before = Tool.f;\n"
    "    var note = 'add ' + n;\n"
    "    Reflect.setField(Tool, 'f', function(a:Int):Int { if (note != 'add ' + n) throw 'lost'; return a + n; });\n"
    "    return Tool.f(1);\n"
    "  }\n"
    "  static function use(a:Int):Int return Tool.f(a);\n"
    "  static function old(a:Int):Int return before(a);\n"
    "  static function deep(n:Int):Int {\n"
    "    Reflect.setField(Tool, 'f', function(a:Int):Int return a == 0 ? 0 : Tool.f(a - 1) + 1);\n"
    "    return Tool.f(n);\n"
    "  }\n"
    "  static function bad(a:Int):Int { Reflect.setField(Tool, 'f', a); return Tool.f(1); }\n"
    "  static function throws(a:Int):Int {\n"
    "    Reflect.setField(Tool, 'f', function(q:Int):Int throw 'inner ' + q);\n"
    "    try return Tool.f(a) catch (e:String) return e.length;\n"
    "  }\n"
    "  static function main() {}\n"
    "}";

static bool call(HxlVM *vm, const char *name, int n, HxlValue *r) {
    HxlValue arg = {.kind = HXL_INT, .as.i32 = n};
    return hxl_call(vm, name, 1, &arg, r);
}
static bool gives(HxlVM *vm, const char *name, int n, int want) {
    HxlValue r;
    return call(vm, name, n, &r) && r.kind == HXL_INT && r.as.i32 == want;
}

int main(void) {
    HxlVM *vm = hxl_new();
    HxlValue r;
    CHECK(vm);
    if (!vm) return 1;
    CHECK(hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    CHECK(gives(vm, "Main.use", 5, 10));
    size_t some = 0;
    for (int i = 1; i <= 500; i++) {
        CHECK(gives(vm, "Main.swap", i, i + 1));
        if (i % 7 == 0) hxl_collect(vm);
        CHECK(gives(vm, "Main.use", 5, 5 + i) && gives(vm, "Tool.f", 6, 6 + i) && gives(vm, "Main.old", 5, 10));
        if (i % 100) continue;
        hxl_collect(vm);
        if (!some) some = hxl_usage(vm).memory;
        CHECK(hxl_usage(vm).memory <= some + 1024);      /* one stand-in is enough */
    }
    CHECK(gives(vm, "Main.deep", 30, 30));
    CHECK(!call(vm, "Main.deep", 1000000, &r));          /* endless nesting is refused, not a crash */
    CHECK(gives(vm, "Main.throws", 7, 7));
    CHECK(!call(vm, "Main.bad", 5, &r) && strstr(hxl_error(vm), "Cannot call 5"));
    CHECK(gives(vm, "Main.swap", 3, 4));
    CHECK(hxl_reload(vm, "Main.hx", source, sizeof source - 1, NULL));
    CHECK(gives(vm, "Tool.f", 6, 12));
    CHECK(gives(vm, "Main.swap", 4, 5) && gives(vm, "Main.use", 1, 5));
    CHECK(!hxl_reload(vm, "Main.hx", "class", 5, NULL));
    CHECK(gives(vm, "Main.use", 1, 5));                  /* a refused reload changes nothing */
    /* running out of memory while a method is replaced */
    CHECK(hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    for (size_t room = 0; room < 4096; room += 64) {
        hxl_collect(vm);
        hxl_limit_memory(vm, hxl_usage(vm).memory + room);
        call(vm, "Main.swap", 9, &r);
        hxl_limit_memory(vm, 0);
        HxlValue got;
        CHECK(call(vm, "Main.use", 1, &got) && (got.as.i32 == 2 || got.as.i32 == 10));
    }
    CHECK(gives(vm, "Main.swap", 9, 10));
    hxl_free(vm);
    return CHECK_DONE();
}
