/* Public types named like those every program loads are refused outside a module of that name. */
#include "libhxl.h"
#include "check.h"

#include <string.h>

static bool compiles(const char *type, const char *other) {
    char source[400];
    int n = snprintf(source, sizeof source, "class Main { public static function f() return 1; static function main() {} }\n%s", type);
    HxlVM *vm = hxl_new();
    if (other) CHECK(hxl_source(vm, "Other.hx", other, strlen(other)));
    bool ok = hxl_compile(vm, "Main.hx", source, (size_t)n);
    HxlValue r;
    if (ok) CHECK(hxl_call(vm, "Main.f", 0, NULL, &r) && r.as.i32 == 1);
    else CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Main.hx:2:") && strstr(hxl_error(vm), "error[DUPLICATE_NAME]"));
    hxl_free(vm);
    return ok;
}

int main(void) {
    static const char *const taken[] = {"Std", "String", "Array", "Int", "Iterable", "Any", "Class", "EReg", "Enum", "EnumValue",
        "IntIterator", "Map", "Math", "Reflect", "StringBuf", "StringTools", "Sys", "Type"};
    static const char *const open[] = {"Date", "DateTools", "Lambda", "List", "UInt", "UnicodeString", "Xml", "Maps"};
    char type[80];
    for (size_t i = 0; i < sizeof taken / sizeof *taken; i++) {
        snprintf(type, sizeof type, "class %s {}", taken[i]);
        CHECK(!compiles(type, NULL));
        snprintf(type, sizeof type, "private class %s {}", taken[i]);
        CHECK(compiles(type, NULL));
    }
    for (size_t i = 0; i < sizeof open / sizeof *open; i++) {
        snprintf(type, sizeof type, "class %s {}", open[i]);
        CHECK(compiles(type, NULL));
    }
    CHECK(!compiles("typedef Sys = Int;", NULL));
    CHECK(!compiles("abstract Type(Int) {}", NULL));
    return CHECK_DONE();
}
