import eval.Vector;
class Main {
	static var grid:Vector<Vector<Int>>;
	static function sum(v:Vector<Int>) { var n = 0; for (x in v) n += x; return n; }
	static function main() {
		var v = new Vector<Int>(4);
		for (i in 0...v.length) v[i] = i * i;
		v[2] += 5; v[0]++;
		trace(v.length, v.join("-"), v.toArray(), sum(v));
		var w = new Vector(4);
		v.blit(0, w, 1, 3); w[0] = 9;
		trace(w.toArray(), w.map(x -> "n" + x).join(","), w.copy() == w);
		v.blit(0, v, 1, 3); trace(v.toArray());
		grid = new Vector(2); grid[0] = v; grid[1] = w;
		trace(grid[1][3], grid[0].length, Vector.fromArrayCopy([1, 2]).toArray());
		trace(new Vector<Null<Int>>(2)[1], v == v);
		trace([for (x in v) x]);
	}
}
