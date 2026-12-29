import haxe.macro.Expr;
class M {
	macro public static function id<T>(e:ExprOf<T>):ExprOf<T> return e;
	macro public static function text(e:Expr):ExprOf<String> return e;
	macro public static function half():ExprOf<Int> return macro 1.5;
	macro public static function list():ExprOf<Array<Int>> return macro [];
	macro public static function logic() {
		var a:Null<Bool> = null;
		var b = a && true;
		return macro $v{b};
	}
}
