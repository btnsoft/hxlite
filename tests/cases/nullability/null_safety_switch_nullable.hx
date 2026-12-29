@:nullSafety class Main {
	static function name(n:Null<Int>):String
		return switch n {
			case 1: "one";
			case 2: "two";
			case _: "other";
		}

	static function only(b:Null<Int>):String {
		var r = "none";
		switch b {
			case 1: r = "one";
		}
		return r;
	}

	static function main() {
		trace(name(1), name(null), only(1), only(null));
	}
}
