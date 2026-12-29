/* A drop runs in the middle of a collection. Whatever it asks of the VM is refused, and the VM goes on. */
#include "libhxl.h"
#include "check.h"

static const char source[] =
    "extern class Thing {}\n"
    "class Main {\n"
    "  public static var calls:Int = 0;\n"
    "  static var held:Array<Dynamic> = [];\n"
    "  public static function touch():Array<Int> { calls++; return [for (i in 0...50) i]; }\n"
    "  public static function hold(a:Dynamic):Void held.push(a);\n"
    "  public static function churn(n:Int):Int { var s = 0; for (i in 0...n) { var a = ['x' + i, 'y']; s += a.length; } return s; }\n"
    "  static function main() {}\n"
    "}";

typedef struct Log { HxlVM *vm; HxlValue kept; int drops, accepted; } Log;

static void meddle(void *ud, void *pointer) {
    Log *l = ud;
    (void)pointer;
    l->drops++;
    HxlValue r, s = {.kind = HXL_STRING, .as.string = {"text", 4}}, n = {.kind = HXL_INT, .as.i32 = 7};
    size_t count = 0;
    l->accepted += hxl_call(l->vm, "Main.touch", 0, NULL, &r);
    l->accepted += hxl_array(l->vm, &r);
    l->accepted += hxl_put(l->vm, &l->kept, 0, &s);
    l->accepted += hxl_length(l->vm, &l->kept, &count);
    l->accepted += hxl_get_static(l->vm, "Main.calls", &r);
    l->accepted += hxl_set_static(l->vm, "Main.calls", &n);
    l->accepted += hxl_compile(l->vm, "Main.hx", source, sizeof source - 1);
    l->accepted += hxl_reload(l->vm, "Main.hx", source, sizeof source - 1, NULL);
    l->accepted += hxl_native(l->vm, "Thing", l, meddle, l, &r);
    l->accepted += hxl_release(l->vm, &l->kept);
    hxl_collect(l->vm);
    CHECK(hxl_error(l->vm) && strstr(hxl_error(l->vm), "dropped"));
    hxl_free(l->vm);
}

int main(void) {
    HxlVM *vm = hxl_new();
    Log l = {.vm = vm};
    HxlValue r, k = {.kind = HXL_INT, .as.i32 = 20000};
    size_t n;
    CHECK(vm && hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    CHECK(hxl_array(vm, &l.kept) && hxl_keep(vm, &l.kept));
    /* an explicit collection */
    for (int i = 0; i < 20; i++) {
        size_t s = hxl_scope(vm);
        CHECK(hxl_native(vm, "Thing", &l, meddle, &l, &r));
        hxl_scope_end(vm, s);
    }
    hxl_collect(vm);
    CHECK(l.drops == 20 && l.accepted == 0);
    /* one that the running program causes */
    for (int i = 0; i < 20; i++) {
        size_t s = hxl_scope(vm);
        CHECK(hxl_native(vm, "Thing", &l, meddle, &l, &r));
        hxl_scope_end(vm, s);
    }
    for (int i = 0; i < 20; i++) CHECK(hxl_call(vm, "Main.churn", 1, &k, &r) && r.as.i32 == 40000);
    hxl_collect(vm);
    CHECK(l.drops == 40 && l.accepted == 0);
    CHECK(hxl_length(vm, &l.kept, &n) && n == 0);
    CHECK(hxl_get_static(vm, "Main.calls", &r) && r.as.i32 == 0);
    /* a reload ends the objects of the old program */
    CHECK(hxl_native(vm, "Thing", &l, meddle, &l, &r) && hxl_call(vm, "Main.hold", 1, &r, NULL));
    CHECK(hxl_reload(vm, "Main.hx", source, sizeof source - 1, NULL) && !hxl_error(vm));
    CHECK(l.drops == 41 && l.accepted == 0);
    /* and so does the end of the VM */
    CHECK(hxl_native(vm, "Thing", &l, meddle, &l, &r) && hxl_keep(vm, &r));
    hxl_free(vm);
    CHECK(l.drops == 42 && l.accepted == 0);
    return CHECK_DONE();
}
