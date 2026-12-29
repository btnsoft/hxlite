#include "run.h"

#define ERR(stmts, text) CHECK_STR(body(stmts), text)
int main(void) {
    /* A failed probe must not add a field requirement to the caller's parameter. */
    CHECK_STR(prog("import haxe.macro.Context; class Main {"
                   " static macro function probe() {"
                   "   try Context.typeof(macro { x.nonexistent; missingName; }) catch (_:Dynamic) {}"
                   "   return macro null; }"
                   " static function read(x) { probe(); return x.value; }"
                   " static function main() Sys.print(read({value:123})); }"), "123");
    /* An optional field is retained only when the whole match succeeds. */
    CHECK_STR(prog("import haxe.macro.Context; class Main {"
                   " static macro function probe() {"
                   "   var t = Context.typeof(macro {field:1}), p = Context.currentPos();"
                   "   var bad = Context.resolveType(macro : { ?a:Int, z:Int }, p);"
                   "   var opt = Context.resolveType(macro : { ?a:Int }, p);"
                   "   var req = Context.resolveType(macro : { a:Int }, p);"
                   "   var r = [Context.unify(t,bad), Context.unify(t,req), Context.unify(t,opt), Context.unify(t,req)];"
                   "   return macro $v{r}; }"
                   " static function main() Sys.print(probe()); }"), "[false,false,true,true]");
    CHECK_STR(prog("import haxe.macro.Context; class Main {"
                   " public static macro function bad() return macro missingName;"
                   " public static macro function ok() return macro 42;"
                   " macro static function probe() { var errors = 0;"
                   "   for (i in 0...220) try Context.typeof(macro Main.bad()) catch (_:Dynamic) errors++;"
                   "   return macro $v{errors}; }"
                   " static function main() { Sys.println(probe()); Sys.println(ok()); } }"), "220\n42\n");
    /* inference and unification */
    CHECK(strstr(body("new haxe.ds.StringMap<Int>().size();"), "has no field size") != NULL);
    CHECK(strstr(body("new haxe.ds.IntMap<Int>().size();"), "has no field size") != NULL);
    CHECK(strstr(body("new haxe.ds.ObjectMap<Main,Int>().size();"), "has no field size") != NULL);
    CHECK_STR(body("var a = []; a.push(1); var s = 0; for (x in a) s += x; Sys.print(s);"), "1");
    ERR("var a = []; a.push(1); a.push(\"x\");", "Main.hx:1:69: error[TYPE_MISMATCH] String should be Int\nFor function argument 'x'");
    ERR("var x:Int = 1.5;", "Main.hx:1:39: error[TYPE_MISMATCH] Float should be Int");
    ERR("var x = 1; x();", "Main.hx:1:50: error[NOT_CALLABLE] Int cannot be called");
    ERR("nope;", "Main.hx:1:39: error[NAME_UNKNOWN] Unknown identifier : nope");
    ERR("\"a\".foo;", "Main.hx:1:43: error[FIELD_NOT_FOUND] String has no field foo");
    ERR("break;", "Main.hx:1:39: error[LOOP_CONTROL] Break outside loop");
    ERR("final a = 1; a = 2;", "Main.hx:1:52: error[ASSIGN_FINAL] Cannot assign to final");
    /* flow */
    CHECK_STR(prog("class Main { static function f(b:Bool):Int { if (b) return 1; } static function main() {} }"),
              "Main.hx:1:46: error[MISSING_RETURN] Missing return: Int");
    CHECK_STR(prog("class Main { static function f(b:Bool):Int { while (true) { if (b) return 1; } } static function main() { Sys.print(f(true)); } }"), "1");
    /* classes */
    CHECK_STR(prog("interface I { function f():Int; } class Main implements I { static function main() {} }"),
              "Main.hx:1:41: error[MISSING_FIELD] Field f needed by I is missing");
    CHECK_STR(prog("class A { public function new() {} public function f() return 1; } class Main extends A { public function f() return 2; static function main() {} }"),
              "Main.hx:1:107: error[OVERRIDE] Field f should be declared with 'override' since it is inherited from superclass A");
    /* enums */
    CHECK_STR(prog("enum E { A; B(n:Int); } class Main { static function main() { var e = B(1); switch e { case A: } } }"),
              "Main.hx:1:84: error[MATCH_INCOMPLETE] Unmatched patterns: B");
    return CHECK_DONE();
}
