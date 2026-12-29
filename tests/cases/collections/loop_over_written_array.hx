class Main {
	static var s = 1;
	static function main() {
		var x = 1, o = {a: 1}, l = [1];
		for (t in [x, x + 1, x]) { trace(t); x = 5; }
		for (t in [o.a, o.a]) { trace(t); o.a = 6; }
		for (t in [l[0], l[0]]) { trace(t); l[0] = 7; }
		for (t in [s, s, s]) { if (t == 5) continue; trace(t); s = 5; }
		trace([for (t in [x, x]) { x += t; t; }]);
		try for (t in [1, -null]) trace(t) catch (e:Dynamic) trace("caught");
		for (t in [f("a"), f("b")]) trace(t);
		for (t in ([] : Array<Int>)) trace(t);
	}
	static function f(v:String) { trace("f" + v); return v; }
}
