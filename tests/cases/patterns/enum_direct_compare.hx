enum Color {
	Red;
	Rgb(r:Int);
}

class Main {
	static function main() {
		var c = Rgb(1);
		trace(Rgb(1) == null);
		trace(c == Rgb(1));
	}
}
