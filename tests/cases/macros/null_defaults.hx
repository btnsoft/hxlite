class Main {
	static function use(x:Dynamic) {}

	static inline function text(a = true, b = "x")
		use(b + a);

	static inline function count(a:Int) {
		a++;
		use(a);
	}

	static function calls(n:Null<Int>, i:Int, q:Bool) {
		text(q);
		text();
		text(q, "z");
		count(n);
		count(3);
	}

	static function main()
		Sys.println(M.show("calls"));
}
