import haxe.macro.Context; import haxe.macro.Expr;
class Main {
  #if macro static function show(e:Expr) return new haxe.macro.Printer().printExpr(e); #end
  macro static function a() return macro $v{show(Context.getTypedExpr(Context.typeExpr(macro (function (?pos:haxe.PosInfos) return pos.lineNumber)())))};
  macro static function b() return switch Context.getTypedExpr(Context.typeExpr(macro (function (?pos:haxe.PosInfos) return pos.lineNumber)())) {
    case macro $_({fileName: $f, lineNumber: $l, className: $c, methodName: $m}): macro $v{show(f) + show(l) + show(c) + show(m)};
    case {expr: x}: macro $v{"no " + Std.string(x)};
  }
  macro static function c() return switch macro f({b: 1, a: 2}) { case macro $_({a: $x, b: $y}): macro $v{show(x) + show(y)}; case _: macro "no"; }
  macro static function d(e:Expr) return macro $v{show(Context.getTypedExpr(Context.typeExpr(e)))};
  static function q(x:Int, ?p:haxe.PosInfos) return p.lineNumber;
  static function main() { trace(a()); trace(b()); trace(c()); trace(d(q(1))); trace(d((function(?x:Int, ?p:haxe.PosInfos) return x)())); trace(d((() -> 1)())); }
}
