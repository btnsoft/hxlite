class Main {
	static inline var JS = false;
	static function main() {
		if (JS) untyped __js__("x");
		trace(1);
	}
}
