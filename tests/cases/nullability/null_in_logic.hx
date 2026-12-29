class Main {
	static function t() return true;
	static function f() return false;
	static function main() {
		var n:Null<Bool> = null, m = new Map<String, Bool>(), o:{?a:Bool} = {};
		Sys.println([n && true, n || false, t() && n, f() || n, n || n]);
		Sys.println([n && t(), n || f(), n && false, n || true]);
		Sys.println([m["a"] && true, t() && o.a, true && n, false || n]);
		Sys.println((n && true) == false);
		Sys.println(!(t() && n));
		Sys.println((t() && n) ? 1 : 2);
		while (t() && n) Sys.println("never");
		switch (n && true) { case null: Sys.println("null"); case true: Sys.println("t"); case false: Sys.println("f"); }
	}
}
