enum abstract Level(Int) to Int {
	var Low = 1;
	var High = 5;
}

class Main {
	static var calls = 0;

	static function low() {
		calls++;
		return Level.Low;
	}

	static function main() {
		var level = Level.Low;
		var high:Int = level.High;
		Sys.println(high);
		Sys.println((low().High : Int) + " " + calls);
	}
}
