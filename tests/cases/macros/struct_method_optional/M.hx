import haxe.macro.Context;
import haxe.macro.Expr;

using haxe.macro.Tools;

class M {
	public static macro function type(e:Expr):Expr
		return macro $v{Std.string(Context.typeof(e).toString())};
}
