/* Calling a script from C and C from a script.
 *
 *     haxe --run tools.Main amalgamate
 *     cc -std=c17 -Idist tests/api/embed.c dist/libhxl.c -lm -o /tmp/embed && /tmp/embed
 *
 * prints
 *     area: 12.50
 *     host: hello from the script
 *     total: 60
 *     hero: Ann has 7 lives
 *     refused: argument 1 is String, expected Float
 */
#include "libhxl.h"

#include <stdio.h>
#include <string.h>

static const char script[] =
    "extern class Host { static function say(text:String):Void; }\n"
    "class Hero {\n"
    "    public var name:String;\n"
    "    public var lives = 3;\n"
    "    public function new(name:String) this.name = name;\n"
    "    public function heal(n:Int):Int return lives += n;\n"
    "}\n"
    "class Main {\n"
    "    static function area(w:Float, h:Float):Float return w * h;\n"
    "    static function greet():Void Host.say('hello from the script');\n"
    "    static function sum(list:Array<Int>):Int { var s = 0; for (n in list) s += n; return s; }\n"
    "    static function main() {}\n"
    "}\n";

static bool say(HxlVM *vm, void *user_data, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)vm; (void)argc; (void)out;
    printf("%s: %.*s\n", (const char *)user_data, (int)argv[0].as.string.length, argv[0].as.string.bytes);
    return true;
}

static int failed(HxlVM *vm) {
    fprintf(stderr, "%s\n", hxl_error(vm));
    hxl_free(vm);
    return 1;
}

int main(void) {
    HxlVM *vm = hxl_new();
    if (!vm) return 1;
    if (!hxl_bind(vm, "Host.say", "(String) -> Void", say, "host")) return failed(vm);
    if (!hxl_compile(vm, "Main.hx", script, strlen(script))) return failed(vm);

    HxlValue result, sides[2] = {hxl_float(5), hxl_float(2.5)};
    if (!hxl_call(vm, "Main.area", 2, sides, &result)) return failed(vm);
    printf("area: %.2f\n", result.as.f64);
    if (!hxl_call(vm, "Main.greet", 0, NULL, NULL)) return failed(vm);

    HxlValue list, item;
    if (!hxl_array(vm, &list)) return failed(vm);
    for (int i = 1; i <= 3; i++) {
        item = hxl_int(i * 10);
        if (!hxl_put(vm, &list, (size_t)i - 1, &item)) return failed(vm);
    }
    if (!hxl_call(vm, "Main.sum", 1, &list, &result)) return failed(vm);
    printf("total: %d\n", (int)result.as.i32);

    /* a value that has to outlive the next call is kept and released */
    HxlValue hero, name = hxl_string("Ann"), four = hxl_int(4), lives;
    if (!hxl_create(vm, "Hero", 1, &name, &hero) || !hxl_keep(vm, &hero)) return failed(vm);
    if (!hxl_method(vm, &hero, "heal", 1, &four, &lives) || !hxl_get(vm, &hero, "name", &name)) return failed(vm);
    printf("hero: %.*s has %d lives\n", (int)name.as.string.length, name.as.string.bytes, (int)lives.as.i32);
    hxl_release(vm, &hero);

    sides[0] = hxl_string("five");
    if (hxl_call(vm, "Main.area", 2, sides, &result)) return 1;
    const char *why = strstr(hxl_error(vm), "argument");
    printf("refused: %s\n", why ? why : hxl_error(vm));
    hxl_free(vm);
    return why ? 0 : 1;
}
