class Main {
	static inline var X = "a" + "b";
	static function main() {
		trace(switch ("ab") {
			case X: 1;
			case _: 2;
		});
	}
}
