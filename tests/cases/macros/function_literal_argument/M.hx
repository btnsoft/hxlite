import haxe.macro.Expr;

/* A function literal for a parameter of function type runs in the macro. */
class M {
	public static macro function apply(f:Int->Int, ?g:Int->Int):Expr
		return macro $v{(f == null ? 0 : f(3)) + (g == null ? 1000 : g(4))};

	public static macro function make(f:() -> Dynamic):Expr
		return macro $v{Std.string(f())};
}
