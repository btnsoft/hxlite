class Main {
	static function seven() return 7;
	static function read(x:Int = seven()) return x;
	static function main() trace(read());
}
