class Main {
	static function touch() { trace("effect"); return 1; }
	static function read(x:Int = (function(n:Int) return 2)(touch())) return x;
	static function main() trace(read(5));
}
