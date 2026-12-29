class Point {
	public var x:Int;
	public var next(get, never):Int;

	public function new(x:Int) this.x = x;

	inline function get_next():Int return x + 1;
	public inline function plus(n:Int):Int return x + n;
	public inline function twice(n:Int):Int return n + n;
	public inline function nothing():Void {}
	public inline function store(n:Int):Void x = n;
	public inline function maybe(?k:Int):Null<Int> return k;
	public inline function ignore(?k:Int):Int return x;
	public static inline function make(x:Int):Point return new Point(x);
	public static inline function same<T>(v:T):T return v;
	public function called(n:Int):Int return n;
	public inline function far(n:Int):Int return plus(n + 1);
}

abstract Meters(Float) from Float {
	public inline function half():Float return this / 2;
}

class Main {
	static function rest(...more:Int) {
		Sys.println(M.tree(more.toArray()));
		return more.toArray().length;
	}

	static function main() {
		var p = new Point(1), k = 2, m:Meters = 3.0;
		Sys.println(M.tree(p.next));
		Sys.println(M.tree(p.plus(k)));
		Sys.println(M.tree(p.plus(p.called(k))));
		Sys.println(M.tree(p.twice(k)));
		Sys.println(M.tree(p.twice(p.x)));
		Sys.println(M.tree(p.nothing()));
		Sys.println(M.tree(p.store(k)));
		Sys.println(M.tree(p.maybe()));
		Sys.println(M.tree(p.maybe(null)));
		Sys.println(M.tree(p.ignore()));
		Sys.println(M.tree(Point.make(4)));
		Sys.println(M.tree(Point.same("s")));
		Sys.println(M.tree(p.called(k)));
		Sys.println(M.tree(p.far(k)));
		Sys.println(M.tree(m.half()));
		Sys.println(rest(1, 2, 3));
		Sys.println(p.plus(k) + p.next);
	}
}
