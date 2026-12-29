abstract W<T>(T) from T { @:to static function s<X>(w:X):Array<X> return [w]; }
abstract V<T>(Array<T>) from Array<T> {
	@:to static function s(w:Array<Int>):String return "ints";
	@:to static function t(w:Array<String>):String return "strs";
}
class Main {
	static function main() {
		var y:W<Int> = 2, s:Array<Int> = y;
		Sys.println(s);
		var a:V<String> = ["1"], b:V<Int> = [2], t:String = a, u:String = b;
		Sys.println(t + u);
	}
}
