enum abstract Color(String) {
	var Red = "r";
	var Blue = "b";
}

enum abstract Level(Float) {
	var Half = 0.5;
	var Full = 1;
}

enum abstract Maybe(Null<Int>) {
	var Nothing = null;
	var Two = 2;
}

class Main {
	static inline var ANY:Any = "z";
	static inline var UNSIGNED:UInt = 5;
	static inline var PLAIN:Int = 7;
	static inline var FRACTION = 1.50;

	static function main() {
		Sys.println(M.tree([Color.Red, Blue].length));
		Sys.println(M.tree({
			var a = Color.Red;
			var b = Level.Half;
			var c = Level.Full;
			var d = Maybe.Two;
			var e = Maybe.Nothing;
			var f = ANY;
			var g = UNSIGNED;
			var h = PLAIN;
			var i = FRACTION;
		}));
		Sys.println(M.values(switch (Color.Blue : Color) {
			case Blue: 1;
			case Red: 2;
			case _: 3;
		}));
	}
}
