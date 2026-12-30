/* A source file that is not UTF-8 is refused, wherever the mistake stands in it. */
#include "libhxl.h"
#include "check.h"

#define MAIN(text) "class Main { static function main() { " text " } }"

static const struct { const char *name, *source; bool valid; } cases[] = {
    {"plain", MAIN("trace('a');"), true},
    {"two, three and four bytes", MAIN("trace('\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80');"), true},
    {"byte order mark", "\xef\xbb\xbf" MAIN(""), true},
    {"last code point before the surrogates", MAIN("trace('\xed\x9f\xbf');"), true},
    {"Latin-1 string", MAIN("trace('\xe9');"), false},
    {"Latin-1 comment", MAIN("/* \xe9 */"), false},
    {"inactive code", MAIN("#if missing \xff #end"), false},
    {"too long a form", MAIN("trace('\xc0\x80');"), false},
    {"half of a pair", MAIN("trace('\xed\xa0\x80');"), false},
    {"past the last code point", MAIN("trace('\xf4\x90\x80\x80');"), false},
    {"cut off", MAIN("trace('\xe2\x82');"), false},
};

int main(void) {
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        HxlVM *vm = hxl_new();
        const bool ok = hxl_compile(vm, "Main.hx", cases[i].source, strlen(cases[i].source));
        const char *why = ok ? "" : hxl_error(vm);
        printf("%-38s %s\n", cases[i].name, ok ? "accepted" : why);
        CHECK(ok == cases[i].valid);
        CHECK(ok || !strcmp(why, "Main.hx:1:1: error[LEX_CHAR] Malformed file. "
                                 "Source files must be encoded with UTF-8."));
        hxl_free(vm);
    }
    return CHECK_DONE();
}
