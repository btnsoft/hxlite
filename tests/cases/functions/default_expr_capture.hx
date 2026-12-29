class Main {
	static function main() {
		var n = 1;
		function read(x:Int = (() -> n)()) return x;
		trace(read());
	}
}
