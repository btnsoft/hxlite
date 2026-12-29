/* Scalar calls must be indistinguishable from protected calls, including
   argument checks, borrowed lifetimes, changed programs and step budgets. */
#include "libhxl.h"
#include "check.h"

static const char code[] =
    "class Main {\n"
    " static function sum(x:Int,y:Int):Int return (x + 2)*y - 4;\n"
    " static function sub(x:Int,y:Int):Int return x-y;\n"
    " static function scale(x:Float):Float return x*1.5+2.0;\n"
    " static function flip(x:Bool):Bool return !x;\n"
    " static function bits(x:Int):Int return (~x & 15) | 16;\n"
    " static function text(x:String):String return x + '!';\n"
    " static function boom():Int throw 'caught';\n"
    " static function spin():Int { var x=0; while(x<20) x++; return x; }\n"
    " static function negated(x:Bool):Void { while (!x) {} }\n"
    " static function compare():Int { var i=0; while (!(i>=500)) i++; return i; }\n"
    " static function nullable(x:Null<Int>):Void { do {} while (x == null); }\n"
    " static var func:(Int,Int)->Int = sum;\n"
    " static function main() {}\n"
    "}\n";
static const char replacement[] =
    "class Main { static function sum(x:Int,y:Int):Int return x+y; static function main() {} }";

static void calls(void) {
    HxlVM *vm = hxl_new();
    HxlValue f, v, tmp, a[2] = {hxl_int(7), hxl_int(4)};
    CHECK(vm && hxl_compile(vm, "Main.hx", code, sizeof code-1));
    CHECK(hxl_get_static(vm, "Main.func", &f) && hxl_keep(vm, &f));
    char name[] = "Main.sum";
    for (int pass = 0; pass < 2; pass++) {
        /* The second pass deliberately follows the allocation guard. */
        if (pass) hxl_limit_memory(vm, hxl_usage(vm).memory + (2u << 20));
        strcpy(name, "Main.sum");
        CHECK(hxl_call(vm, name, 2, a, &v) && v.kind == HXL_INT && v.as.i32 == 32);
        CHECK(hxl_apply(vm, &f, 2, a, &v) && v.kind == HXL_INT && v.as.i32 == 32);
        CHECK(hxl_usage(vm).steps == 1);
        CHECK(hxl_apply(vm, &f, 2, a, NULL));
        CHECK(!hxl_apply(vm, &f, 1, a, &v));
        CHECK(!hxl_apply(vm, &f, 2, NULL, &v));
        CHECK(!hxl_call(vm, name, 2, (HxlValue[]){a[0], hxl_string("s")}, &v));
        CHECK(hxl_error(vm) && strstr(hxl_error(vm), "argument 2"));
        strcpy(name, "Main.sub");
        CHECK(hxl_call(vm, name, 2, a, &v) && v.as.i32 == 3);
        CHECK(!hxl_error(vm));
        CHECK(!hxl_call(vm, "Ma", 0, NULL, NULL));
        tmp = hxl_float(4);
        CHECK(hxl_call(vm, "Main.scale", 1, &tmp, &tmp) && tmp.kind == HXL_FLOAT && tmp.as.f64 == 8);
        CHECK(hxl_call(vm, "Main.scale", 1, a, &v) && v.kind == HXL_FLOAT && v.as.f64 == 12.5);
        tmp = hxl_bool(false);
        CHECK(hxl_call(vm, "Main.flip", 1, &tmp, &v) && v.kind == HXL_BOOL && v.as.boolean);
        CHECK(hxl_call(vm, "Main.bits", 1, a, &v) && v.as.i32 == 24);
        tmp = hxl_string("ok");
        CHECK(hxl_call(vm, "Main.text", 1, &tmp, &v) && v.kind == HXL_STRING &&
            v.as.string.length == 3 && !memcmp(v.as.string.bytes, "ok!", 3));
        CHECK(!hxl_call(vm, "Main.boom", 0, NULL, &v) && hxl_exception(vm, &v));
        CHECK(hxl_call(vm, "Main.sum", 2, a, &v) && !hxl_exception(vm, &tmp));
        hxl_limit_steps(vm, 1);
        CHECK(!hxl_call(vm, "Main.spin", 0, NULL, &v) && strstr(hxl_error(vm), "Step limit"));
        hxl_limit_steps(vm, 20);
        tmp = hxl_bool(false);
        CHECK(!hxl_call(vm, "Main.negated", 1, &tmp, &v) && strstr(hxl_error(vm), "Step limit"));
        CHECK(!hxl_call(vm, "Main.compare", 0, NULL, &v) && strstr(hxl_error(vm), "Step limit"));
        tmp = hxl_null();
        CHECK(!hxl_call(vm, "Main.nullable", 1, &tmp, &v) && strstr(hxl_error(vm), "Step limit"));
        CHECK(hxl_apply(vm, &f, 2, a, &v) && v.as.i32 == 32 && hxl_usage(vm).steps == 1);
        hxl_limit_steps(vm, 0);
        CHECK(hxl_array(vm, &tmp));
        CHECK(hxl_apply(vm, &f, 2, a, &v) && v.as.i32 == 32);
        size_t len;
        CHECK(!hxl_length(vm, &tmp, &len));
    }
    hxl_limit_memory(vm, 0);
    CHECK(hxl_call(vm, "Main.sum", 2, a, &v) && v.as.i32 == 32);
    /* With the lean library, reload really fits within the larger budget.
       A refused candidate must leave both the cache and kept references live. */
    size_t used = hxl_usage(vm).memory;
    hxl_limit_memory(vm, used + 4096);
    CHECK(!hxl_reload(vm, "Main.hx", replacement, sizeof replacement-1, NULL));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Out of memory"));
    CHECK(hxl_call(vm, "Main.sum", 2, a, &v) && v.as.i32 == 32);
    CHECK(hxl_apply(vm, &f, 2, a, &v) && v.as.i32 == 32);
    hxl_limit_memory(vm, used + 1500000);
    CHECK(hxl_reload(vm, "Main.hx", replacement, sizeof replacement-1, NULL));
    CHECK(hxl_call(vm, "Main.sum", 2, a, &v) && v.as.i32 == 11);
    CHECK(!hxl_apply(vm, &f, 2, a, &v));
    hxl_free(vm);
}

static void std_loading(void) {
    HxlVM *vm = hxl_new();
    const char *src =
        "class Main { static function failed():String { try throw 'oops' catch(e:haxe.Exception) return e.message; }"
        " static function logged() trace(123); static function main() {} }";
    HxlValue r;
    CHECK(hxl_compile(vm, "Main.hx", src, strlen(src)));
    CHECK(hxl_has(vm, "haxe.Log.formatOutput", NULL));
    CHECK(hxl_call(vm, "Main.failed", 0, NULL, &r) && r.kind == HXL_STRING &&
          r.as.string.length == 4 && !memcmp(r.as.string.bytes, "oops", 4));
    hxl_free(vm);
    for (int preload = 0; preload < 2; preload++) {
        vm = hxl_new();
        if (preload) CHECK(hxl_define(vm, "hxl_preload_std", "1"));
        CHECK(hxl_compile(vm, "Main.hx", replacement, sizeof replacement-1));
        CHECK(hxl_has(vm, "haxe.Log.formatOutput", NULL) == (preload != 0));
        hxl_free(vm);
    }
}

int main(void) {
    calls();
    std_loading();
    return CHECK_DONE();
}
