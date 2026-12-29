class Main {
	static inline function err(s:String) { if (s == "q") return; throw s; }
	static function f(b:Bool):Int { if (b) return 1; err("x"); }
	static function main() f(true);
}
