/* Kernels that print "name milliseconds checksum". Runs unchanged on Haxe --interp and on hxlite. */
class Body {
	public var x:Float;
	public var y:Float;
	public var vx = 0.0;
	public var vy = 0.0;

	public function new(x:Float, y:Float) {
		this.x = x;
		this.y = y;
	}

	public function step(dt:Float):Void {
		x += vx * dt;
		y += vy * dt;
	}
}

enum Tree {
	Leaf;
	Node(l:Tree, v:Int, r:Tree);
}

class Main {
	static function fib(n:Int):Int
		return n < 2 ? n : fib(n - 1) + fib(n - 2);

	static function loop():Int {
		var s = 0;
		for (i in 0...3000000)
			s = (s + i * 7) & 0xFFFFFF;
		return s;
	}

	static function sieve():Int {
		var n = 400000, a = [for (i in 0...n + 1) true], c = 0;
		for (i in 2...n + 1)
			if (a[i]) {
				c++;
				var j = i * 2;
				while (j <= n) {
					a[j] = false;
					j += i;
				}
			}
		return c;
	}

	static function bodies():Int {
		var all = [for (i in 0...40) new Body(i, i * 2 % 7)];
		for (t in 0...100) {
			for (a in all)
				for (b in all)
					if (a != b) {
						var dx = b.x - a.x, dy = b.y - a.y, d = dx * dx + dy * dy + 1;
						a.vx += dx / d * 0.01;
						a.vy += dy / d * 0.01;
					}
			for (a in all)
				a.step(0.1);
		}
		return Std.int(all[3].x * 1000);
	}

	static function maps():Int {
		var m = new Map<String, Int>(), s = 0;
		for (i in 0...100000) {
			var k = "key" + (i % 5000);
			m[k] = (m.exists(k) ? m[k] : 0) + i % 10;
		}
		for (v in m)
			s += v;
		return s;
	}

	static function strings():Int {
		var b = new StringBuf(), n = 0;
		for (i in 0...60000) {
			b.add(i);
			b.addChar(44);
		}
		for (p in b.toString().split(","))
			n += p.length;
		return n;
	}

	static function insert(t:Tree, v:Int):Tree
		return switch t {
			case Leaf: Node(Leaf, v, Leaf);
			case Node(l, x, r): v < x ? Node(insert(l, v), x, r) : v > x ? Node(l, x, insert(r, v)) : t;
		}

	static function trees():Int {
		var t = Leaf, x = 1;
		for (i in 0...20000) {
			x = (x * 1103 + 12345) & 0xFFFF;
			t = insert(t, x);
		}
		function depth(t:Tree):Int
			return switch t {
				case Leaf: 0;
				case Node(l, _, r): 1 + Std.int(Math.max(depth(l), depth(r)));
			}
		return depth(t);
	}

	static function closures():Int {
		var a = [for (i in 0...1000) i], s = 0;
		for (k in 0...200)
			s = (s + Lambda.fold(a.map(x -> x * k).filter(x -> x & 1 == 0), (x, y) -> (x + y) & 0xFFFF, 0)) & 0xFFFFFF;
		return s;
	}

	static function measure(name:String, f:() -> Int):Void {
		var t = Sys.time();
		var r = f();
		Sys.println(name + " " + (Sys.time() - t) * 1000 + " " + r);
	}

	static function main() {
		measure("calls", () -> fib(27));
		measure("loop", loop);
		measure("sieve", sieve);
		measure("bodies", bodies);
		measure("maps", maps);
		measure("strings", strings);
		measure("trees", trees);
		measure("closures", closures);
	}
}
