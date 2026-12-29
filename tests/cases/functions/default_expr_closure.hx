class Main {
	static function number(x:Float = (function() return 0.)()) return x;
	static function twice(x:Int = (n -> n * 2)(21)) return x;
	static function nested(x:Int = (function(f:Void->Int) return f())(() -> 7)) return x;
	static function main() {
		function local(x:Int = (function(n = 4) { return n + 1; })()) return x;
		trace(number(), number(3.5), twice(), twice(null), twice(6));
		trace(nested(), local(), local(9));
	}
}
