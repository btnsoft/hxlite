import haxe.macro.Context; import haxe.macro.Expr;
class Main {
  macro static function b() return switch Context.getTypedExpr(Context.typeExpr(macro (function (?pos:haxe.PosInfos) return pos.lineNumber)())) {
    case {expr: ECall(_, [{expr: EObjectDecl(l)}])}: macro $v{[for (f in l) f.field + " " + f.quotes + " " + Reflect.fields(f).length + " " + f.expr.expr].join(";")};
    case {expr: x}: macro $v{"no " + Std.string(x)};
  }
  macro static function c() return switch macro f({b: 1, a: 2}) { case macro $_({b: $y, a: $x}): macro "yes"; case _: macro "no"; }
  macro static function d() return switch Context.getTypedExpr(Context.typeExpr(macro {b: 1, "a": 2})) { case macro {b: $y, a: $x}: macro "yes"; case {expr: EObjectDecl(l)}: macro $v{[for (f in l) f.field + " " + f.quotes + " " + Reflect.fields(f)].join(";")}; case _: macro "no"; }
  macro static function e() return switch macro f({"b": 1}) { case macro $_({b: $y}): macro "yes"; case _: macro "no"; }
  macro static function g() return switch macro f({b: 1}) { case macro $_({"b": $y}): macro "yes"; case _: macro "no"; }
  static function main() { trace(b()); trace(c()); trace(d()); trace(e()); trace(g()); }
}
