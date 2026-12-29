import haxe.macro.Expr; using haxe.macro.ExprTools; using haxe.macro.ComplexTypeTools; using haxe.macro.TypeTools;
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e));
static function main() {
 var es = [macro 1 + 2 * x, macro { var a = 1, b; trace('a$b'); }, macro if (a) b else c, macro for (i in 0...5) { i; }, macro do x++ while (y), macro switch x { case 1, 2 if (y): 3; case _: }, macro try a catch (e:Int) b, macro function f(a = 1) return a, macro {a: 1, b: 2}, macro (a : Int), macro cast(a, Int), macro @:m(1) x, macro a ? b : c, macro new A(1, z), macro a.b, macro a[1], macro -a, macro { return; }, macro throw a, macro a is Int, macro untyped a, macro [a, b => c]];
 for (e in es) { var n = 0, ids = []; function w(e:Expr) { n++; switch e.expr { case EConst(CIdent(s)): ids.push(s); case _: e.iter(w); } } w(e); Sys.println(n + " " + ids); }
 for (e in es) { function m(e:Expr):Expr return switch e.expr { case EConst(CIdent(s)): {expr: EConst(CIdent(s + "_")), pos: e.pos}; case _: e.map(m); } Sys.println(m(e).toString()); }
 for (i => e in [macro 1, macro -1, macro 1.5, macro "a", macro [1, 2], macro {a: 1, b: "x"}, macro true, macro null, macro 1 + 2 * 3, macro "a" + 1, macro !false, macro 7 % 4 << 2, macro 1 < 2 && 3 >= 4, macro x, macro f(), macro true ? 1 : 2, macro (1), macro 0x10, macro ~5, macro 1 / 2, macro 5 & 3 | 8 ^ 1, macro "a" == "a", macro @:x 1, macro [1 => 2]]) t("v" + i, () -> e.getValue());
 t("ct", () -> (macro:Array<{a:Int}>).toString());
}}
