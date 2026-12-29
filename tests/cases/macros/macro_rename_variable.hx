import haxe.macro.Context; import haxe.macro.Type;
class Main { macro static function m() { var t = Context.typeExpr(macro { var a = 1; var b = a + 2; a + b; }); var n = 0; var seen = [];
  function go(e:TypedExpr) { switch e.expr { case TVar(v, _): haxe.macro.TypeTools.setVarName(v, "z" + n++); seen.push(v.name); case _: } haxe.macro.TypedExprTools.iter(e, go); } go(t);
  return macro $v{seen.join(",")}; }
  static function main() { trace(m()); trace(haxe.macro.Compiler.getDefine("source-header")); } }
