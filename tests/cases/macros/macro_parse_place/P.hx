import haxe.macro.Context;
class P {
	macro public static function f(e) {
		return try Context.parse(haxe.macro.ExprTools.getValue(e), e.pos) catch (x:haxe.macro.Expr.Error) macro $v{x.message + " " + Context.getPosInfos(x.pos).min + "-" + Context.getPosInfos(x.pos).max};
	}
}
