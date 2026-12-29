class Sample {
	public function new() Main.count++;
	public inline function value():Float return -2147483648.25;
}
class Main {
	public static var count = 0;
	static inline var min = Math.ceil(-2147483648.25);
	static inline var max = Math.floor(2147483647.75);
	static function def(n:Int = Math.floor(-2147483647.75)) return n;
	static inline function upConstant(x:Float) return Math.ceil(x);
	static function runtime(x:Float) return [Math.ceil(x), Math.floor(x), Math.round(x)];
	static function main() {
		trace(min, max, def(), upConstant(-2147483648.5));
		trace(Math.ceil(-2147483648.0), Math.floor(-2147483648.0), Math.round(-2147483648.0));
		trace(Math.ceil(-2147483649.0), Math.ceil(-2147483647.0 - 1), Math.floor(-2147483648.0 + 0.5));
		trace(Math.ceil(2147483647.25), Math.floor(2147483648.0), Math.round(2147483647.5));
		trace(runtime(-2147483648.0), runtime(-2147483648), runtime(-2147483648.25), runtime(-2147483647.75));
		var x = -2147483648.0;
		var up = Math.ceil;
		trace(Math.ceil(x), up(-2147483648.0), Math.ceil(-2147483648.0 % 4294967296.0));
		trace(Math.ceil(new Sample().value()), count);
		trace(Math.ceil(Math.NaN), Math.floor(Math.NEGATIVE_INFINITY), Math.ceil(Math.POSITIVE_INFINITY));
	}
}
