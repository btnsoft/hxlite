class Main {
	static macro function f(a:haxe.macro.Expr, b:Int, ?c:Int)
		return macro 1;
	static function main() {
		f(1);
		trace(nope);
	}
}
