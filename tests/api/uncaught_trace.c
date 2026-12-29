#include "libhxl.h"
#include "check.h"

/* Formatting a thrown object can itself execute a throw and catch. */
static const char program[] =
    "class Trouble {\n"
    "    public function new() {}\n"
    "    function nested():Void throw 'nested';\n"
    "    public function toString() {\n"
    "        try nested() catch (_:Dynamic) {}\n"
    "        return 'original';\n"
    "    }\n"
    "}\n"
    "class Main {\n"
    "    static function fail():Void throw new Trouble();\n"
    "    public static function run():Void fail();\n"
    "    public static function direct():Void throw 'next';\n"
    "    public static function ok():Void {}\n"
    "}\n";

int main(void) {
    HxlVM *vm = hxl_new();
    CHECK(vm);
    if (!vm) return CHECK_DONE();
    CHECK(hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    CHECK(!hxl_call(vm, "Main.run", 0, NULL, NULL));
    CHECK(hxl_error(vm) && !strcmp(hxl_error(vm),
        "Main.hx:10: Uncaught exception original\nMain.hx:11: Called from here"));
    CHECK(!hxl_call(vm, "Main.direct", 0, NULL, NULL));
    CHECK(hxl_error(vm) && !strcmp(hxl_error(vm), "Main.hx:12: Uncaught exception next"));
    CHECK(hxl_call(vm, "Main.ok", 0, NULL, NULL));
    CHECK(!hxl_error(vm));
    hxl_free(vm);
    return CHECK_DONE();
}
