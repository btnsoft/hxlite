import haxe.ds.Vector;
enum One { Only; }
enum abstract Level(Int) from Int { var Low:Int = 1; var High:Level = 2; }
class Parent { function new() {} public function name() return "parent"; }
class Child extends Parent { public function new() super(); }
class Other extends Parent {}
class Main {
	static inline var fallback = null ?? 5;
	static inline var kept = 1 ?? 5;
	static inline function nested(n:Int) { { { return n + 1; } } }
	static function once():Int { do { return 1; } while (false); }
	static function only():String {
		var e:One = Only;
		return switch e { case Only: "only"; };
	}
	static function even(n:Int) return switch n {
		case n % 2 == 0 => true: "even";
		case _: "odd";
	}
	static function main() {
		trace(fallback, kept, nested(3), once(), only(), even(4), even(5));
		trace(new Other().name(), new Child().name());
		var v = new Vector<Int>(3);
		var c = v.copy();
		c[0] = 7;
		trace(v[0] == 7, c[0]);
		var d:Dynamic = 3;
		switch d { case 3: trace("three"); case _: trace("else"); }
		switch ([1, 2]) { case [a, b]: trace(a + b); }
		var l:Level = 2;
		trace(switch l { case Low: "low"; case High: "high"; });
	}
}
