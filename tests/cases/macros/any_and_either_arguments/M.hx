import haxe.extern.EitherType;
import haxe.macro.Expr;

class M {
	static function kind(v:Dynamic):String
		return Reflect.hasField(v, "pos") ? "code " + haxe.macro.ExprTools.toString(v) : "value " + v;

	public static macro function any(v:Any)
		return macro $v{kind(v)};

	public static macro function either(v:EitherType<String, Expr>)
		return macro $v{kind(v)};

	public static macro function loose(v:Dynamic)
		return macro $v{kind(v)};
}
