/* Exceptions as values: what nobody caught comes to the host, what the host throws arrives as it is. */
#include "libhxl.h"
#include "check.h"

#define LOAD(vm, s) CHECK(hxl_compile(vm, "Main.hx", s, strlen(s)) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0))

static const char program[] =
    "enum Reason { Lost(what:String); Other; }\n"
    "class Failure extends haxe.Exception { public var code:Int; public function new(text:String, code:Int) { super(text); this.code = code; } }\n"
    "extern class Host { static function fail(kind:Int):Int; static function again(f:() -> Void):Void; static function plain():Void; }\n"
    "class Main {\n"
    "  public static var count = 0;\n"
    "  static function number():Void throw 42;\n"
    "  static function text():Void throw 'broken';\n"
    "  static function reason():Void throw Lost('key');\n"
    "  static function failure():Void throw new Failure('no disk', 7);\n"
    "  static function fine():Int return 1;\n"
    "  static function forever():Void while (true) {}\n"
    "  static function nothing():Void throw null;\n"
    "  static function shown():Void throw new Shown();\n"
    "  static function caught(kind:Int):String {\n"
    "    try { Host.fail(kind); return 'none'; }\n"
    "    catch (e:Failure) { return 'failure ' + e.code; }\n"
    "    catch (e:Reason) { return switch e { case Lost(w): 'lost ' + w; case Other: 'other'; } }\n"
    "    catch (e:Int) { return 'int ' + e; }\n"
    "    catch (e:String) { return 'string ' + e; }\n"
    "    catch (e:haxe.Exception) { return 'exception ' + e.message; }\n"
    "  }\n"
    "  static function through(kind:Int):String {\n"
    "    var f = switch kind { case 0: failure; case 1: reason; case 2: number; default: text; };\n"
    "    try { Host.again(f); return 'none'; }\n"
    "    catch (e:Failure) { return 'failure ' + e.code; }\n"
    "    catch (e:Reason) { return 'reason'; }\n"
    "    catch (e:Dynamic) { return 'dynamic ' + e; }\n"
    "  }\n"
    "  static function refused():String { try { Host.plain(); return 'none'; } catch (e:String) { return e; } }\n"
    "  static function main() {}\n"
    "}\n"
    "class Shown { public function new() {} public function toString():String { Main.count++; return 'shown'; } }\n";

static HxlValue made;
static bool fail(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)out;
    HxlValue v, args[2];
    switch (a[0].as.i32) {
    case 0:
        args[0] = hxl_string("from C");
        args[1] = hxl_int(9);
        return hxl_create(vm, "Failure", 2, args, &v) && hxl_throw(vm, &v);
    case 1: args[0] = hxl_string("door"); return hxl_enum_create(vm, "Reason.Lost", 1, args, &v) && hxl_throw(vm, &v);
    case 2: v = hxl_int(5); return hxl_throw(vm, &v);
    case 3: v = hxl_string("words"); return hxl_throw(vm, &v);
    case 4: v = hxl_int(5); hxl_throw(vm, &v); return hxl_fail(vm, "the last one counts");
    case 5: v = hxl_int(6); hxl_fail(vm, "not this"); return hxl_throw(vm, &v);
    case 6: return hxl_throw(vm, &made);
    default: return hxl_throw(vm, NULL);
    }
}
/* Calls the script and passes on whatever it throws. */
static bool again(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)out;
    HxlValue e;
    if (hxl_apply(vm, &a[0], 0, NULL, NULL)) return true;
    return hxl_exception(vm, &e) && hxl_throw(vm, &e);
}
static bool plain(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)a; (void)out;
    HxlValue e;
    /* thrown and caught inside: nothing is left for the host */
    HxlValue two = hxl_int(2);
    CHECK(hxl_call(vm, "Main.caught", 1, &two, &e) && !strcmp(e.as.string.bytes, "int 5"));
    CHECK(!hxl_exception(vm, &e));
    return hxl_fail(vm, "plain");
}

static void bind(HxlVM *vm) {
    CHECK(hxl_bind(vm, "Host.fail", "(Int) -> Int", fail, NULL));
    CHECK(hxl_bind(vm, "Host.again", NULL, again, NULL));
    CHECK(hxl_bind(vm, "Host.plain", "() -> Void", plain, NULL));
}

static void outward(HxlVM *vm) {
    HxlValue e, x;
    size_t index, count;
    e = hxl_int(77);
    CHECK(!hxl_exception(vm, &e) && e.as.i32 == 77);
    CHECK(!hxl_call(vm, "Main.number", 0, NULL, NULL));
    CHECK(strstr(hxl_error(vm), "42"));
    CHECK(hxl_exception(vm, &e));
    CHECK(e.kind == HXL_INT && e.as.i32 == 42);
    CHECK(hxl_exception(vm, &e) && e.as.i32 == 42);       /* asked twice */
    CHECK(!hxl_call(vm, "Main.text", 0, NULL, NULL));
    CHECK(hxl_exception(vm, &e) && e.kind == HXL_STRING && !strcmp(e.as.string.bytes, "broken"));
    CHECK(!hxl_call(vm, "Main.reason", 0, NULL, NULL));
    CHECK(hxl_exception(vm, &e));
    const char *name = hxl_enum(vm, &e, &index, &count);
    CHECK(name && !strcmp(name, "Lost") && count == 1);
    CHECK(hxl_enum_get(vm, &e, 0, &x) && !strcmp(x.as.string.bytes, "key"));
    CHECK(!hxl_call(vm, "Main.failure", 0, NULL, NULL));
    CHECK(strstr(hxl_error(vm), "no disk"));
    CHECK(hxl_exception(vm, &e) && e.kind == HXL_OBJECT);
    CHECK(hxl_class(vm, &e) && !strcmp(hxl_class(vm, &e), "Failure"));
    CHECK(hxl_get(vm, &e, "code", &x) && x.as.i32 == 7);
    CHECK(hxl_get(vm, &e, "message", &x) && !strcmp(x.as.string.bytes, "no disk"));
    CHECK(!hxl_call(vm, "Main.nothing", 0, NULL, NULL));
    CHECK(hxl_exception(vm, &e) && e.kind == HXL_NULL);
    /* the text is made once, the value is the one that was thrown */
    CHECK(!hxl_call(vm, "Main.shown", 0, NULL, NULL) && strstr(hxl_error(vm), "shown"));
    CHECK(hxl_get_static(vm, "Main.count", &x) && x.as.i32 == 1);
    CHECK(hxl_exception(vm, &e) && !strcmp(hxl_class(vm, &e), "Shown"));
    /* it lives as long as nothing else is called, or longer when it is kept */
    CHECK(!hxl_call(vm, "Main.failure", 0, NULL, NULL));
    hxl_collect(vm);
    CHECK(hxl_exception(vm, &e) && hxl_keep(vm, &e));
    CHECK(hxl_call(vm, "Main.fine", 0, NULL, &x));
    CHECK(!hxl_exception(vm, &x));
    hxl_collect(vm);
    CHECK(hxl_get(vm, &e, "code", &x) && x.as.i32 == 7);
    CHECK(hxl_release(vm, &e));
    /* failures that are not exceptions */
    CHECK(!hxl_call(vm, "Main.number", 0, NULL, NULL));
    CHECK(!hxl_call(vm, "Main.missing", 0, NULL, NULL) && !hxl_exception(vm, &e));
    CHECK(!hxl_call(vm, "Main.number", 0, NULL, NULL));
    CHECK(!hxl_call(vm, "Main.fine", 1, &x, NULL) && !hxl_exception(vm, &e));
    hxl_limit_steps(vm, 1000);
    CHECK(!hxl_call(vm, "Main.forever", 0, NULL, NULL) && !hxl_exception(vm, &e));
    hxl_limit_steps(vm, 0);
}

static void inward(HxlVM *vm) {
    static const char *const want[] = {"failure 9", "lost door", "int 5", "string words", "string the last one counts", "int 6"};
    static const char *const passed[] = {"failure 7", "reason", "dynamic 42", "dynamic broken"};
    HxlValue r, k;
    for (int i = 0; i < 6; i++) {
        k = hxl_int(i);
        CHECK(hxl_call(vm, "Main.caught", 1, &k, &r));
        CHECK_STR(r.as.string.bytes, want[i]);
    }
    for (int i = 0; i < 4; i++) {
        k = hxl_int(i);
        CHECK(hxl_call(vm, "Main.through", 1, &k, &r));
        CHECK_STR(r.as.string.bytes, passed[i]);
    }
    CHECK(hxl_call(vm, "Main.refused", 0, NULL, &r) && !strcmp(r.as.string.bytes, "plain"));
    /* a value that has ended, or none, is an ordinary refusal */
    CHECK(hxl_object(vm, &made));
    CHECK(hxl_call(vm, "Main.fine", 0, NULL, &r));
    k = hxl_int(6);
    CHECK(hxl_call(vm, "Main.caught", 1, &k, &r) && strstr(r.as.string.bytes, "reference has ended"));
    k = hxl_int(7);
    CHECK(hxl_call(vm, "Main.caught", 1, &k, &r) && !strncmp(r.as.string.bytes, "string", 6));
}

static void replaced(HxlVM *vm) {
    HxlValue e;
    CHECK(!hxl_call(vm, "Main.failure", 0, NULL, NULL));
    CHECK(hxl_reload(vm, "Main.hx", program, sizeof program - 1, NULL));
    CHECK(!hxl_exception(vm, &e));
    hxl_collect(vm);
    CHECK(!hxl_call(vm, "Main.failure", 0, NULL, NULL));
    CHECK(!hxl_reload(vm, "Main.hx", "class", 5, NULL));
    CHECK(!hxl_exception(vm, &e));
    CHECK(!hxl_call(vm, "Main.failure", 0, NULL, NULL) && hxl_exception(vm, &e));
    LOAD(vm, "class Main { static function main() {} }");
    CHECK(!hxl_exception(vm, &e));
    hxl_collect(vm);
    CHECK(!hxl_exception(NULL, &e) && !hxl_throw(NULL, &e));
    /* thrown with nobody to catch it, then the program goes away */
    CHECK(hxl_array(vm, &e) && !hxl_throw(vm, &e));
    LOAD(vm, "class Main { static function f():Void throw 1; static function main() {} }");
    hxl_collect(vm);
    CHECK(hxl_array(vm, &e) && !hxl_throw(vm, &e));
    CHECK(hxl_reload(vm, "Main.hx", "class Main { static function main() {} }", 40, NULL));
    hxl_collect(vm);
    CHECK(hxl_call(vm, "Main.main", 0, NULL, NULL));
}

int main(void) {
    HxlVM *vm = hxl_new();
    bind(vm);
    LOAD(vm, program);
    outward(vm);
    inward(vm);
    replaced(vm);
    hxl_free(vm);
    return CHECK_DONE();
}
