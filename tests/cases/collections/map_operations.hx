enum Key {
	Plain;
	With(n:Int);
}

class Obj {
	public var n:Int;

	public function new(n)
		this.n = n;
}

class Holder {
	public var m:Map<String, Int>;
	public var late:Map<Int, Float>;

	public function new()
		m = new Map();
}

class Main {
	static function attempt(name:String, f:() -> Void) {
		try {
			f();
			Sys.println(name + ": ok");
		} catch (e:Dynamic) {
			Sys.println(name + ": " + Std.string(e));
		}
	}

	static function generic<K, V>(m:Map<K, V>, k:K, other:K, v:V) {
		Sys.println([m.exists(k), m.exists(other)] + " " + m.get(k) + " " + m[other]);
		m[other] = v;
		m.set(k, v);
		Sys.println(m[k] == m[other]);
	}

	static function ints() {
		var m = new Map<Int, String>();
		Sys.println(m.exists(0) + " " + m.get(0) + " " + m[0]);
		for (i in 0...40)
			m[i * 7 - 50] = "v" + i;
		m[-50] = "again";
		var s = m[1000] = "kept";
		Sys.println(s + " " + m[1000] + " " + m[-50] + " " + m.exists(-43) + " " + m.exists(-44));
		Sys.println(m.remove(-43) + " " + m.remove(-43) + " " + m.exists(-43) + " " + m[-43]);
		m[-43] = "back";
		Sys.println([for (k => v in m) k + "=" + v].join(","));
		m[2147483647] = "max";
		m[-2147483648] = "min";
		Sys.println(m[2147483647] + m[-2147483648] + m[2147483647 + 1]);
		var nothing:Map<Int, Null<Int>> = [1 => null];
		Sys.println(nothing.exists(1) + " " + nothing[1] + " " + nothing.exists(2) + " " + nothing[2]);
		m.clear();
		Sys.println(m.exists(1000) + " " + m[1000]);
		m[3] = "new";
		Sys.println(m.toString());
	}

	static function strings() {
		var m:Map<String, Int> = [];
		for (i in 0...100)
			m["k" + i % 37] = (m.exists("k" + i % 37) ? m["k" + i % 37] : 0) + i;
		Sys.println([for (k => v in m) k + ":" + v].join(" "));
		m["k1"]++;
		m["k1"] += 10;
		Sys.println(m["k1"] + " " + m["nope"] + " " + m.get("") + " " + m.exists(""));
		m[""] = 5;
		m["ş\x00x"] = 6;
		Sys.println(m[""] + " " + m["ş" + String.fromCharCode(0) + "x"] + " " + m["ş"]);
		var a = m["a"] = m["b"] = 9;
		Sys.println(a + m["a"] + m["b"]);
		for (k in [for (k in m.keys()) k])
			if (k.length == 2)
				m.remove(k);
		for (i in 0...6)
			m["z" + i] = i;
		Sys.println([for (k in m.keys()) k].join(" "));
		var c = m.copy();
		c["z0"] = 77;
		Sys.println(m["z0"] + " " + c["z0"]);
	}

	static function objects() {
		var a = new Obj(1), b = new Obj(1);
		var m = new Map<Obj, Int>();
		m[a] = 1;
		Sys.println(m.exists(a) + " " + m.exists(b) + " " + m[b]);
		m[b] = 2;
		Sys.println(m[a] + " " + m[b] + " " + m.remove(a) + " " + m[a]);
		var t:Map<{x:Int}, String> = [];
		var k = {x: 1};
		t[k] = "here";
		k.x = 2;
		Sys.println(t[k] + " " + t[{x: 2}]);
		var e = new Map<Key, Int>();
		e[Plain] = 1;
		e[With(3)] = 2;
		e[With(3)] += 5;
		Sys.println(e[Plain] + " " + e[With(3)] + " " + e.exists(With(4)) + " " + [for (v in e) v].length);
	}

	static function nulls() {
		var m:Map<String, Int> = null;
		attempt("null get", () -> Sys.println(m["a"]));
		attempt("null set", () -> m["a"] = 1);
		attempt("null exists", () -> Sys.println(m.exists("a")));
		var h = new Holder();
		attempt("late", () -> h.late[1] = 2);
		h.late = new Map();
		h.late[1] = 2;
		h.m["q"] = 3;
		Sys.println(h.late[1] + h.m["q"]);
	}

	static function nullKeys() {
		var o = new Map<Obj, Int>(), none:Obj = null;
		attempt("object", () -> Sys.println(o[none] + " " + o.exists(none)));
		attempt("object set", () -> o[none] = 4);
		attempt("object again", () -> Sys.println(o[none] + " " + o.exists(none)));
		var s = new Map<String, Int>(), text:String = null;
		attempt("string", () -> Sys.println(s[text]));
		attempt("string exists", () -> Sys.println(s.exists(text)));
		attempt("string set", () -> s[text] = 4);
		var i = new Map<Int, Int>(), number:Null<Int> = null;
		attempt("int", () -> Sys.println(i[number]));
		attempt("int exists", () -> Sys.println(i.exists(number)));
		attempt("int set", () -> i[number] = 4);
		var float:Dynamic = 1.0;
		attempt("float", () -> i[float] = 9);
		Sys.println(s + " " + i);
	}

	static function dynamics() {
		var d:Dynamic = new haxe.ds.IntMap<Int>();
		d.set(4, 5);
		Sys.println(d.get(4) + " " + d.exists(5));
		var s = new haxe.ds.StringMap<Array<Int>>();
		s.set("l", []);
		s.get("l").push(8);
		Sys.println(s.get("l") + " " + s.exists("m"));
		var get = s.get, set = s.set;
		set("m", [1, 2]);
		Sys.println(get("m"));
		var i:haxe.Constraints.IMap<String, Array<Int>> = s;
		i.set("n", [3]);
		Sys.println(i.get("n") + " " + i.exists("m"));
	}

	static function growing() {
		var m = new Map<Int, Int>();
		for (i in 0...5)
			m[i] = i;
		for (k in [for (k in m.keys()) k])
			for (j in 0...20)
				m[k * 100 + j] = j;
		var n = 0, sum = 0;
		for (k => v in m) {
			n++;
			sum += k * v;
			m[k] = v + 1;
		}
		Sys.println(n + " " + sum);
		var big = new Map<String, Array<Int>>();
		for (i in 0...20000) {
			var k = "key" + i % 3000;
			if (!big.exists(k))
				big[k] = [];
			big[k].push(i);
		}
		var total = 0;
		for (v in big)
			for (x in v)
				total += x;
		Sys.println(total);
	}

	static function main() {
		ints();
		strings();
		objects();
		nulls();
		nullKeys();
		dynamics();
		growing();
		generic([1 => "a"], 1, 2, "b");
		generic(["x" => 1.5], "x", "y", 2.5);
		generic([Plain => 1], Plain, With(1), 3);
	}
}
