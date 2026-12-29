abstract Meters(Int) from Int to Int {
	public var twice(get, never):Int;

	public function new(n:Int)
		this = n;

	function get_twice():Int
		return this * 2;

	public function add(n:Int):Meters
		return this + n;

	@:op(A * B) static function times(a:Meters, b:Meters):Meters
		return new Meters((a : Int) * (b : Int));
}

enum Shape {
	Dot;
	Box(w:Int, name:String);
}

class Counter {
	public var reads(get, set):Int;

	var stored = 5;
	var calls = 0;

	public function new() {}

	function get_reads():Int {
		calls++;
		return stored;
	}

	function set_reads(n:Int):Int {
		calls += 10;
		return stored = n;
	}

	public function run():Int
		return M.rebuild({
			var q = reads;
			reads = q + 1;
			stored += 2;
			calls;
		});
}

class Main {
	static function main() {
		/* a body put into another function */
		var f = M.inFunction({
			var z = 3;
			Sys.println(z);
		});
		f();
		var k = 10;
		var g = M.inFunction({
			k++;
			Sys.println(k);
		});
		g();
		/* declarations moved to the front: two variables of one name stay two */
		Sys.println(M.hoist({
			var a = 1;
			var f = function(x) {
				var a = x;
				return a + 1;
			};
			for (i in 0...3)
				a += i;
			a * 100 + f(5);
		}));
		/* one throw used twice */
		Sys.println(M.twice(throw "no"));
		/* every node made anew */
		Sys.println(M.rebuild({
			var m = new Meters(3);
			[(m * m : Int), m.twice, (m.add(1) : Int)];
		}));
		Sys.println(M.rebuild(switch Box(3, "x") {
			case Dot: "dot";
			case Box(w, name) if (w > 5): name;
			case Box(w, name): name + w;
		}));
		Sys.println(new Counter().run());
		Sys.println(M.rebuild([for (key => v in ["a" => 1]) key + v]));
		Sys.println(M.rebuild(try {
			throw "text";
			1;
		} catch (e:String) e.length + 5));
		Sys.println(M.rebuild({
			var made = [];
			for (x in [1, 2])
				made.push(() -> x);
			[for (f in made) f()];
		}));
	}
}
