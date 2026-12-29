/* Running out of memory while the frames of an exception are kept must leave the VM able to keep
 * the next ones. */
#include "libhxl.h"
#include "check.h"

static const char source[] =
    "class Main {\n"
    "  static function down(n:Int, fail:Bool):Int {\n"
    "    if (n == 0) { if (fail) throw 'deep'; return 0; }\n"
    "    return down(n - 1, fail) + 1;\n"
    "  }\n"
    "  public static function calm(n:Int):Int return down(n, false);\n"
    "  public static function fails(n:Int):Int return down(n, true);\n"
    "  public static function caught(n:Int):Int {\n"
    "    try down(n, true) catch (e:haxe.Exception) return e.stack.length;\n"
    "    return -1;\n"
    "  }\n"
    "  static function main() {}\n"
    "}";

static bool call(HxlVM *vm, const char *name, int n, HxlValue *r) {
    HxlValue arg = {.kind = HXL_INT, .as.i32 = n};
    return hxl_call(vm, name, 1, &arg, r);
}
static bool said(HxlVM *vm, const char *text) { return hxl_error(vm) && strstr(hxl_error(vm), text); }

/* first: how deep the exception goes that sizes the kept frames beforehand, or 0 for none */
static void starved(int first, int depth) {
    HxlVM *vm = hxl_new();
    CHECK(vm);
    if (!vm) return;
    HxlValue r;
    CHECK(hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    CHECK(call(vm, "Main.calm", depth, &r) && r.as.i32 == depth);
    if (first) CHECK(!call(vm, "Main.fails", first, &r) && said(vm, "deep"));
    int refused = 0;
    for (int i = 0; i < 3; i++) {
        hxl_collect(vm);
        hxl_limit_memory(vm, hxl_usage(vm).memory + 64);
        CHECK(!call(vm, "Main.fails", depth, &r));
        if (said(vm, "Out of memory")) refused++;
        hxl_limit_memory(vm, 0);
    }
    CHECK(refused == 3);
    CHECK(!call(vm, "Main.fails", depth, &r) && said(vm, "deep"));
    CHECK(call(vm, "Main.caught", depth, &r) && r.kind == HXL_INT && r.as.i32 > depth);
    CHECK(call(vm, "Main.calm", depth, &r) && r.as.i32 == depth);
    hxl_free(vm);
}

int main(void) {
    starved(0, 200);
    starved(2, 200);
    starved(40, 240);
    return CHECK_DONE();
}
