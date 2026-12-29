/* The candidate's initializers may update VM settings through a host function. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

enum { BUDGET = 16 << 20 };

typedef struct Settings {
    const char *module;
    int prints, changes;
    char *padding;
} Settings;

static const char *resolve(void *ud, const char *path, size_t *length) {
    if (strcmp(path, "Env.hx")) return NULL;
    const char *s = ((Settings *)ud)->module;
    *length = strlen(s);
    return s;
}

static void output(void *ud, const char *s, size_t n, bool error) {
    CHECK(!error && n == 1 && s[0] == '!');
    ((Settings *)ud)->prints++;
}

/* A source copy this large only fits once the original limit is gone. */
static bool fits(HxlVM *vm, const char *padding) {
    if (!hxl_source(vm, "Spare.hx", padding, BUDGET)) {
        CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Out of memory"));
        return false;
    }
    CHECK(hxl_source(vm, "Spare.hx", NULL, 0));
    return true;
}

static bool configure(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)argc; (void)argv;
    Settings *s = ud;
    s->changes++;
    hxl_output(vm, output, s);
    hxl_resolver(vm, resolve, s);
    hxl_limit_steps(vm, 0);
    hxl_limit_memory(vm, s->changes == 1 ? 2 * BUDGET : 0);
    CHECK(fits(vm, s->padding));
    static const char module[] = "class Saved { public static var value = 2; }";
    if (!hxl_source(vm, "Saved.hx", module, sizeof module - 1) || !hxl_define(vm, "updated", "")) return false;
    *out = hxl_int(7);
    return true;
}

int main(void) {
    static const char module[] = "class Saved { public static var value = 1; }";
    static const char check[] =
        "class Main {"
        " static function read():Int { Sys.print('!'); return Saved.value + Env.value #if updated + 100 #end; }"
        " static function work():Int { var n = 0; for (i in 0...5000) n++; return n; }"
        " static function main() {} }";
    static const char candidate[] =
        "extern class Host { static function configure():Int; }"
        "class Main { static var n = init();"
        " static function init():Int { var x = Host.configure(); Sys.print('!'); return x; }"
        " static function main() {} }";
    const char *const required[] = {"Main.missing", "() -> Void"};
    const HxlReload reject = {.functions = required, .function_count = 1};
    Settings old = {.module = "class Env { public static var value = 10; }"};
    Settings next = {.module = "class Env { public static var value = 20; }", .padding = malloc(BUDGET)};
    if (!next.padding) return 1;
    memset(next.padding, ' ', BUDGET);
    HxlVM *vm = hxl_new();
    hxl_limit_memory(vm, BUDGET);
    hxl_limit_steps(vm, 500);
    hxl_output(vm, output, &old);
    hxl_resolver(vm, resolve, &old);
    CHECK(hxl_source(vm, "Saved.hx", module, sizeof module - 1));
    CHECK(hxl_bind(vm, "Host.configure", "() -> Int", configure, &next));
    CHECK(hxl_compile(vm, "Main.hx", check, sizeof check - 1));
    HxlValue v = {0};
    CHECK(hxl_call(vm, "Main.read", 0, NULL, &v) && v.kind == HXL_INT && v.as.i32 == 11);

    CHECK(!hxl_reload(vm, "Main.hx", candidate, sizeof candidate - 1, &reject));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Main.missing"));
    CHECK(next.changes == 1 && next.prints == 1);
    CHECK(!fits(vm, next.padding));
    CHECK(!hxl_call(vm, "Main.work", 0, NULL, NULL));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Step limit"));
    CHECK(hxl_reload(vm, "Main.hx", check, sizeof check - 1, NULL));
    CHECK(hxl_call(vm, "Main.read", 0, NULL, &v) && v.kind == HXL_INT && v.as.i32 == 11);
    CHECK(old.prints == 2 && next.prints == 1);

    CHECK(hxl_reload(vm, "Main.hx", candidate, sizeof candidate - 1, NULL));
    CHECK(next.changes == 2 && next.prints == 2);
    CHECK(fits(vm, next.padding));
    CHECK(hxl_reload(vm, "Main.hx", check, sizeof check - 1, NULL));
    CHECK(hxl_call(vm, "Main.read", 0, NULL, &v) && v.kind == HXL_INT && v.as.i32 == 122);
    CHECK(hxl_call(vm, "Main.work", 0, NULL, &v) && v.kind == HXL_INT && v.as.i32 == 5000);
    CHECK(old.prints == 2 && next.prints == 3);
    hxl_free(vm);
    free(next.padding);
    return CHECK_DONE();
}
