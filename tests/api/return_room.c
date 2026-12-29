/* The host's result must have a reference slot before a method with effects runs. */
#include "libhxl.h"
#include "check.h"

static const char source[] =
    "class Main {\n"
    "  public static var calls:Int = 0;\n"
    "  static var word:String = 'done';\n"
    "  static var object:Array<Int> = [1];\n"
    "  public static function text():String { calls++; return word; }\n"
    "  public static function array():Array<Int> { calls++; return object; }\n"
    "  public static function any():Dynamic { calls++; return word; }\n"
    "  public static function scalar():Int { calls++; return calls; }\n"
    "  static function main() {}\n"
    "}";

static void returns(const char *name, HxlKind kind, bool discard) {
    HxlVM *vm = hxl_new();
    CHECK(vm);
    if (!vm) return;
    CHECK(hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    HxlValue r, calls, held[80];
    CHECK(hxl_call(vm, name, 0, NULL, &r));
    int count = 1;
    for (int i = 0; i < 80; i++) {
        CHECK(hxl_array(vm, &held[i]));
        CHECK(hxl_keep(vm, &held[i]));
        hxl_collect(vm);
        hxl_limit_memory(vm, hxl_usage(vm).memory);
        bool ok = hxl_call(vm, name, 0, NULL, discard ? NULL : &r);
        hxl_limit_memory(vm, 0);
        if (ok) {
            count++;
            if (!discard) {
                CHECK(r.kind == kind);
                if (kind == HXL_STRING) CHECK(r.as.string.length == 4 && !memcmp(r.as.string.bytes, "done", 4));
            }
        } else {
            CHECK(!discard && kind != HXL_INT);
            CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Out of memory"));
        }
        CHECK(hxl_get_static(vm, "Main.calls", &calls));
        CHECK(calls.kind == HXL_INT && calls.as.i32 == count);
        if (calls.kind == HXL_INT && calls.as.i32 != count) {
            fprintf(stderr, "%s at %d kept refs, discard=%d, expected %d got %d\n", name, i + 1, discard, count, calls.as.i32);
            break;
        }
    }
    CHECK(hxl_call(vm, name, 0, NULL, &r) && r.kind == kind);
    hxl_free(vm);
}

int main(void) {
    returns("Main.text", HXL_STRING, false);
    returns("Main.any", HXL_STRING, false);
    returns("Main.array", HXL_ARRAY, false);
    returns("Main.text", HXL_STRING, true);
    returns("Main.scalar", HXL_INT, false);
    return CHECK_DONE();
}
