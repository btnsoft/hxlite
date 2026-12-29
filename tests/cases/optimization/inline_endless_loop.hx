class Main {
	static inline function stop(s:String):Int {
		while (true) {}
	}
	static function f(b:Bool):Int {
		if (b) return 1;
		stop("x");
	}
	static function main() trace(f(true));
}
