/* Reading and writing a map costs the steps of the library calls it stands for, whatever the VM does
 * instead, so a step limit ends a script at the same place. */
#include "libhxl.h"
#include "check.h"

#include <stdio.h>

static const struct { const char *code; unsigned steps; } uses[] = {
    {"", 5}, {"a[i] = 1;", 7}, {"s['k' + i] = 1;", 7}, {"o[k] = i;", 7}, {"a.set(i, 1);", 7},
    {"a[i];", 7}, {"s.get('k');", 7}, {"o.exists(k);", 7}, {"a[i] = 1; a[i] += 1;", 11},
};

int main(void) {
    for (size_t i = 0; i < sizeof uses / sizeof *uses; i++) {
        char source[600];
        const int n = snprintf(source, sizeof source,
            "class Main { static var a:Map<Int, Int>; static function main() {}\n"
            "  static function work(i:Int) { a = new Map(); var s = new Map<String, Int>();\n"
            "    var o = new Map<{x:Int}, Int>(); var e = new Map<Int, Int>(); var k = {x: 1}; %s } }", uses[i].code);
        HxlVM *vm = hxl_new();
        const HxlValue arg = {.kind = HXL_INT, .as.i32 = 3};
        CHECK(vm && hxl_compile(vm, "Main.hx", source, (size_t)n));
        CHECK(hxl_call(vm, "Main.work", 1, &arg, NULL));
        CHECK(hxl_usage(vm).steps == uses[i].steps);
        hxl_limit_steps(vm, uses[i].steps);
        CHECK(hxl_call(vm, "Main.work", 1, &arg, NULL));
        hxl_limit_steps(vm, uses[i].steps - 1);
        CHECK(!hxl_call(vm, "Main.work", 1, &arg, NULL));
        hxl_free(vm);
    }
    return CHECK_DONE();
}
