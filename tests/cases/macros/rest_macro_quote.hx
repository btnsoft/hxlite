class Main {
	static macro function sum() return macro function(...r) {
		var x:Int = 0;
		for (v in r) x += v;
		return x;
	};

	static function main() {
		var f = sum();
		trace(f(3, 5));
	}
}
