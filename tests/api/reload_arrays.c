/* A reload can keep a large array without room for a second backing store.
 * Rejecting a later object must still leave all of the old array intact. */
#include "libhxl.h"
#include "check.h"

static const char code[] =
    "class Main {"
    " static var data:Array<Dynamic> = [];"
    " static var alias:Array<Dynamic>;"
    " static var bad:Array<Dynamic> = [];"
    " static function fill() {"
    "   for (i in 0...131072) data.push(i);"
    "   data[1] = data; data[2] = [7,8,9]; data[3] = data[2];"
    "   alias = data; bad.push(() -> 1);"
    " }"
    " static function valid():Bool return alias == data && data[1] == data"
    "   && data[2] == data[3] && data[3][1] == 8 && data[131071] == 131071;"
    " static function grow() { data.push(42); return alias[131072]; }"
    " static function main() {}"
    "}";

int main(void) {
    const char *state[] = {"Main.data", "Main.alias", "Main.bad"};
    HxlReload how = {.state = state, .state_count = 3};
    HxlVM *vm = hxl_new();
    HxlValue held, value;
    CHECK(vm && hxl_compile(vm, "Main.hx", code, sizeof code - 1));
    CHECK(hxl_call(vm, "Main.fill", 0, NULL, NULL));
    CHECK(hxl_get_static(vm, "Main.data", &held) && hxl_keep(vm, &held));
    hxl_collect(vm);
    CHECK(!hxl_reload(vm, "Main.hx", code, sizeof code - 1, &how));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "function"));
    CHECK(hxl_at(vm, &held, 131071, &value) && value.as.i32 == 131071);
    CHECK(hxl_call(vm, "Main.valid", 0, NULL, &value) && value.as.boolean);

    how.state_count = 2;
    hxl_collect(vm);
    size_t limit = hxl_usage(vm).memory + (1500u << 10);
    hxl_limit_memory(vm, limit);
    for (int i = 0; i < 3; i++) {
        CHECK(hxl_reload(vm, "Main.hx", code, sizeof code - 1, &how));
        hxl_collect(vm);
        CHECK(hxl_usage(vm).peak_memory <= limit);
        CHECK(hxl_call(vm, "Main.valid", 0, NULL, &value) && value.as.boolean);
    }
    CHECK(!hxl_at(vm, &held, 0, &value));
    hxl_limit_memory(vm, 0);
    CHECK(hxl_call(vm, "Main.grow", 0, NULL, &value) && value.as.i32 == 42);
    hxl_free(vm);
    return CHECK_DONE();
}
