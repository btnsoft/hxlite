/* What the compiler has to say about programs that are fine: through the public header only. */
#include "libhxl.h"
#include "check.h"

static char said[4096], printed[256];
static void listen(void *ud, const char *text, size_t n, bool error) {
    (void)ud;
    char *to = error ? said : printed;
    size_t room = error ? sizeof said : sizeof printed, at = strlen(to);
    if (n > room - at - 1) n = room - at - 1;
    memcpy(to + at, text, n);
    to[at + n] = 0;
}
static void reports(const char *program, const char *want, int line) {
    HxlVM *vm = hxl_new();
    hxl_output(vm, listen, NULL);
    said[0] = printed[0] = 0;
    bool ok = hxl_compile(vm, "Main.hx", program, strlen(program));
    check_count++;
    if (!ok || strcmp(said, want)) {
        check_failed++;
        fprintf(stderr, "line %d: %s\n  got  \"%s\"\n  want \"%s\"\n", line, ok ? "other warnings" : hxl_error(vm), said, want);
    }
    hxl_free(vm);
}
#define REPORTS(program, want) reports(program, want, __LINE__)
#define MAIN(body) "class Main { static function main() { " body " } }"

int main(void) {
    REPORTS(MAIN("trace(1);"), "");
    REPORTS(MAIN("$type(1.5);"), "Main.hx:1:45: warning (WInfo) Float\n");
    REPORTS(MAIN("switch (1) { case 1: case 1: case _: }"), "Main.hx:1:60: warning (WUnusedPattern) This case is unused\n");
    REPORTS(MAIN("switch (1) { case 1: case 2 | 1: case _: }"), "Main.hx:1:69: warning (WUnusedPattern) This pattern is unused\n");
    REPORTS("class Main { @:deprecated static function f() {} static function main() f(); }", "Main.hx:1:73: warning (WDeprecated) Usage of this field is deprecated\n");
    REPORTS("class Main { @:deprecated(\"use g\") static function f() {} static function main() f(); }", "Main.hx:1:82: warning (WDeprecated) use g\n");
    /* switched off for a field, for a class, and on again below it */
    REPORTS("class Main { @:haxe.warning(\"-WInfo\") static function main() $type(1); }", "");
    REPORTS("@:haxe.warning(\"-WAll\") class Main { static function main() $type(1); }", "");
    REPORTS("@:haxe.warning(\"-WAll\") class Main { @:haxe.warning(\"+WInfo\") static function main() $type(1); }", "Main.hx:1:92: warning (WInfo) Int\n");

    /* they come before the error of a program that fails, and none is left for the next one */
    HxlVM *vm = hxl_new();
    hxl_output(vm, listen, NULL);
    const char *bad = MAIN("$type(1); var x:Int = \"a\";"), *good = MAIN("");
    CHECK(!hxl_compile(vm, "Main.hx", bad, strlen(bad)));
    CHECK(strstr(hxl_error(vm), "Main.hx:1:45: warning (WInfo) Int") && strstr(hxl_error(vm), "String should be Int"));
    said[0] = 0;
    CHECK(hxl_compile(vm, "Main.hx", good, strlen(good)) && !said[0]);
    hxl_free(vm);
    return CHECK_DONE();
}
