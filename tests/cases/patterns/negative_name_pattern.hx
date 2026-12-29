class Main {
	static inline var A = 1;
	static function main() {
		switch 1 {
			case -A: trace("a");
			case _: trace("b");
		}
	}
}
