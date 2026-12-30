/* Text crossing a byte boundary and a returned small array growing out of its first slots. */
#include "libhxl.h"
#include "check.h"

static const char code[] =
    "class Main {"
    " static function read(s:String):Array<Int> return [s.length, 1, 2, 3];"
    " static function main() {}"
    "}";

int main(void) {
    HxlVM *vm = hxl_new();
    if (!vm || !hxl_compile(vm, "Main.hx", code, sizeof code - 1))
        return 1;

    char text[32];
    HxlValue a, out;
    for (int n = 0; n <= 16; n++) {
        memset(text, 'x', sizeof text);
        memcpy(text + n, "\0\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80", 10);
        HxlValue s = hxl_bytes(text, (size_t)n + 10);
        CHECK(hxl_call(vm, "Main.read", 1, &s, &a));
        CHECK(hxl_at(vm, &a, 0, &out) && out.kind == HXL_INT && out.as.i32 == n + 4);
        s.as.string.length--;
        CHECK(!hxl_call(vm, "Main.read", 1, &s, &out));
        CHECK(hxl_error(vm) && strstr(hxl_error(vm), "UTF-8"));
    }

    HxlValue empty = hxl_bytes(NULL, 0), next = hxl_int(4);
    CHECK(hxl_call(vm, "Main.read", 1, &empty, &a) && hxl_keep(vm, &a));
    hxl_collect(vm);
    hxl_limit_memory(vm, hxl_usage(vm).memory);
    CHECK(!hxl_put(vm, &a, 4, &next));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Out of memory"));
    hxl_limit_memory(vm, 0);
    CHECK(hxl_put(vm, &a, 4, &next));
    hxl_collect(vm);
    for (int i = 0; i < 5; i++)
        CHECK(hxl_at(vm, &a, (size_t)i, &out) && out.kind == HXL_INT && out.as.i32 == i);
    CHECK(hxl_release(vm, &a));
    hxl_collect(vm);
    hxl_free(vm);
    return CHECK_DONE();
}
