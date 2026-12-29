/* External C17 consumer. Include only the public hxlite header and ISO C headers. */
#include "libhxl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ != 201710L
#error "Use ISO C17"
#endif

typedef struct {
    unsigned calls;
    int32_t factor;
} State;

static bool scale(void *opaque, int32_t argument, int32_t *out) {
    State *state = opaque;
    int64_t result = (int64_t)state->factor * argument;
    state->calls++;
    if (result > INT32_MAX || result < INT32_MIN) return false;
    *out = (int32_t)result;
    return true;
}

static bool compile_tick(HxlVM *vm) {
    char source[] =
        "extern class Host { public static function twice(n:Int):Int; }\n"
        "class Main {\n"
        "  public static function tick(n:Int):Int { return Host.twice(n) + 1; }\n"
        "  static function main() { tick(99); }\n"
        "}\n";
    bool ok = hxl_compile(vm, "Main.hx", source, sizeof source - 1);
    memset(source, 0, sizeof source);
    return ok;
}

static bool tick(HxlVM *vm, int32_t n, int32_t expected) {
    HxlValue input = {.kind = HXL_INT, .as.i32 = n};
    HxlValue output = {.kind = HXL_VOID};
    return hxl_call(vm, "Main.tick", 1, &input, &output)
        && output.kind == HXL_INT && output.as.i32 == expected;
}

#define REQUIRE(test) do { \
    if (!(test)) { \
        fprintf(stderr, "C17 host check failed at line %d: %s\n", __LINE__, #test); \
        goto cleanup; \
    } \
} while (0)

int main(void) {
    int status = EXIT_FAILURE;
    State a = {0, 2}, b = {0, 3};
    HxlVM *left = hxl_new(), *right = hxl_new();
    HxlValue arg = {.kind = HXL_BOOL, .as.boolean = true};
    HxlValue out = {.kind = HXL_VOID};
    REQUIRE(left && right && left != right);
    REQUIRE(hxl_bind_i32(left, "Host.twice", scale, &a));
    REQUIRE(hxl_bind_i32(right, "Host.twice", scale, &b));
    REQUIRE(compile_tick(left) && compile_tick(right));
    REQUIRE(a.calls == 0 && b.calls == 0);
    REQUIRE(tick(left, 6, 13));
    REQUIRE(tick(right, 6, 19));
    REQUIRE(tick(left, -2, -3));
    REQUIRE(a.calls == 2 && b.calls == 1);
    REQUIRE(!hxl_call(left, "Main.tick", 1, &arg, &out));
    REQUIRE(hxl_error(left) && hxl_error(left)[0] != '\0');
    REQUIRE(a.calls == 2 && b.calls == 1);
    hxl_free(right);
    right = NULL;
    REQUIRE(tick(left, 0, 1));
    REQUIRE(a.calls == 3 && b.calls == 1);
    status = EXIT_SUCCESS;
cleanup:
    if (right && right != left) hxl_free(right);
    if (left) hxl_free(left);
    if (status == EXIT_SUCCESS) puts("PASS C17 host contract");
    return status;
}
