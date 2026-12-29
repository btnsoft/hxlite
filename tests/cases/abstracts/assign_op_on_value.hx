class Main {
	static function f() { trace("f"); return 1; }
	static function main() {
		var a = 1, s = "x";
		trace((a + 1) += 2, (f()) += 2, (a - 1) *= 5, a);
		(s + 1) += 2;
		([a][0]) += 2;
		trace(s, a);
	}
}
