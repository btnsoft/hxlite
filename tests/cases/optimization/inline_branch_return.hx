class Main {
	static inline function pick(c:Bool) {
		if (c) {
			return 1;
		} else {
			trace("no");
		}
		return 2;
	}
	static function main() {
		trace(pick(true));
	}
}
