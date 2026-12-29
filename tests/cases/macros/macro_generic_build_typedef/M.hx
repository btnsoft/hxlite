import haxe.macro.Context;
import haxe.macro.Expr;
class M {
  static function b():ComplexType {
    var t = Context.getLocalType();
    return switch t {
      case TInst(_, [TInst(_.get() => {kind:KExpr({expr:EConst(CInt(v))})}, _), t]): var n = Std.parseInt(v);
        ComplexType.TAnonymous([for (i in 0...n) {name:"v" + i, pos:Context.currentPos(), kind:FVar(haxe.macro.TypeTools.toComplexType(t))}]);
      case t: trace(t); macro:Int;
    }
  }
}
