/* A number whose text is longer than the memory left fails. It is never read in part, and the
 * memory for it counts against the limit. */
#include "libhxl.h"
#include "check.h"

static const char program[] =
    "class Main {\n"
    " static var text = '';\n"
    " static function make():Void { text = '1'; for (_ in 0...22) text += text; }\n"
    " static function read():Float return Std.parseFloat(text + 'e-4194303');\n"
    " static function short():Float return Std.parseFloat('12.5');\n"
    " static function main() {} }";

int main(void) {
    enum { LENGTH = 1 << 22 };
    HxlVM *vm = hxl_new();
    HxlValue v;
    CHECK(hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    CHECK(hxl_call(vm, "Main.make", 0, NULL, NULL));
    CHECK(hxl_call(vm, "Main.read", 0, NULL, &v) && v.as.f64 > 1.1 && v.as.f64 < 1.2);

    /* room for the text with its exponent, but not for another copy of it */
    hxl_limit_memory(vm, 2 * (size_t)LENGTH + LENGTH / 2);
    CHECK(!hxl_call(vm, "Main.read", 0, NULL, &v));
    CHECK(strstr(hxl_error(vm), "MEMORY") != NULL);
    CHECK(hxl_call(vm, "Main.short", 0, NULL, &v) && v.as.f64 == 12.5);

    hxl_limit_memory(vm, 0);
    CHECK(hxl_call(vm, "Main.read", 0, NULL, &v) && v.as.f64 > 1.1 && v.as.f64 < 1.2);
    hxl_free(vm);
    return CHECK_DONE();
}
