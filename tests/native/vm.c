#include "run.h"

int main(void) {
    /* A quoted pattern can include alternatives, group ends and extended-mode whitespace. */
    CHECK_STR(body("var r = new EReg('\\\\Qa|b\\\\E', ''); Sys.print([r.match('a|b'), r.match('a')]);"
                   "var s = new EReg('(?x)^\\\\Q )|# \\\\E$', ''); Sys.print(s.match(' )|# '));"), "[true,false]true");
    /* Only evaluate the target once, and the right hand side only when needed. */
    CHECK_STR(body("var a:Array<Null<Int>> = [null,17,19]; var i=0, x=6;"
                   "var v = (a[i++] ?" "?= ++x); var w = (a[i++] ?" "?= ++x);"
                   "Sys.print([i,x,v,w]); Sys.print(a);"), "[2,7,7,17][7,17,19]");
    CHECK_STR(prog("enum Box { Wrap(b:Dynamic); }"
                   "class T { public function new() {} public function toString():String throw 'oops'; }"
                   "class Main { static function main() { var a = [Wrap([new T()])]; var count = 0;"
                   " for (i in 0...450) try Std.string(a) catch (e:Dynamic) {"
                   "   if (e != 'oops') throw e; count++; } Sys.print(count); } }"), "450");
    /* 32 bit arithmetic */
    CHECK_STR(body("var m = 2147483647; m++; Sys.print(m); Sys.print(' ' + (-2147483648 - 1)); Sys.print(' ' + (65536 * 65536 + 1));"), "-2147483648 2147483647 1");
    CHECK_STR(body("Sys.print(1 << 33); Sys.print(' ' + (-1 >>> 28)); Sys.print(' ' + (-17 % 5)); Sys.print(' ' + 7 / 2);"), "2 15 -2 3.5");
    /* closures share variables */
    CHECK_STR(body("var n = 0; var f = () -> ++n; f(); f(); Sys.print(n);"), "2");
    CHECK_STR(body("var fs = [for (i in 0...3) () -> i]; for (f in fs) Sys.print(f());"), "012");
    /* exceptions cross frames and natives */
    CHECK_STR(body("function f(n:Int):Int { if (n == 0) throw 'deep'; return f(n - 1) + 1; } try f(50) catch (e:String) Sys.print(e);"), "deep");
    CHECK_STR(body("try [3, 1, 2].sort((a, b) -> throw 'cmp') catch (e:String) Sys.print(e);"), "cmp");
    CHECK_STR(body("var a:Array<Int> = null; try a.push(1) catch (e) Sys.print(e.message);"), "Null Access");
    CHECK_STR(body("function f(n:Int):Int return f(n + 1) + 1; try f(0) catch (e) Sys.print(e.message);"), "Stack overflow");
    CHECK_STR(body("throw 'x';"), "Main.hx:1: Uncaught exception x");
    /* printing an operand may go so deep that the frames move */
    CHECK_STR(prog("class D { public function new() {} static function down(n:Int):Int return n == 0 ? 0 : down(n - 1) + 1; public function toString() return 'd' + down(300); }"
                   "class Main { static function main() { var d:Dynamic = new D(), s = 'a' + d; try s += d - 1 catch (e:Dynamic) s += '!' + e; Sys.print(s); } }"),
              "ad300!Invalid operation: d300 - 1");
    /* the same machine compiles again after errors */
    HxlVM *vm = hxl_new();
    CHECK_STR(run(vm, "class Main { static function main() Sys.print(1); }"), "1");
    CHECK(strstr(run(vm, "class Main { static function main() Sys.print(x); }"), "NAME_UNKNOWN") != NULL);
    CHECK(!hxl_main(vm));
    CHECK_STR(run(vm, "class Main { static var n = 40; static function main() Sys.print(n + 2); }"), "42");
    hxl_free(vm);
    return CHECK_DONE();
}
