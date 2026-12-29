class Main {
	static inline var JS = false;
	static function early():Int {
		return 5;
		untyped __js__("never");
	}
	static function main() {
		if (JS) untyped __js__("x");
		if (1 > 2) { var a = untyped foo; trace(a); } else trace("else");
		trace(JS ? untyped foo(1) : 4, true || untyped foo(), !JS || untyped foo(), early());
		while (false) untyped foo();
		for (i in 0...3) {
			if (i == 1) break;
			trace(i);
			continue;
			untyped foo();
		}
	}
}
