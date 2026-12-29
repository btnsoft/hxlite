class Main {
	static inline function fail(s:String) { throw s; }
	static extern inline function log(s:String) { Sys.println(s); fail(s); }
	static function plain(s:String) { throw s; }
	static function one(b:Bool) { if (b) return "ok"; else fail("one"); }
	static function two(b:Bool):Int { if (b) return 2; log("two"); }
	static function three(b:Bool):Int { if (b) return 3; inline plain("three"); }
	static function four(b:Bool):Int { var x:Int; if (b) x = 4; else fail("four"); return x; }
	static function five(n:Int):Int { switch n { case 5: return 5; case _: fail("five"); } }
	static function main() {
		Sys.println([one(true), "" + two(true), "" + three(true), "" + four(true), "" + five(5)].join(" "));
		for (f in [() -> one(false), () -> "" + two(false), () -> "" + three(false), () -> "" + four(false), () -> "" + five(6)])
			try f() catch (e:String) Sys.println("caught " + e);
		inline function die(s:String):Dynamic throw s;
		var r = [for (i in 0...3) if (i == 5) die("no") else i];
		Sys.println(r);
	}
}
