@:nullSafety(Strict)
class Main {
	static var saved:Null<()->Int> = null;
	static function now(f:()->Int):Int return f() + 1;
	static function later(f:()->Int) saved = f;
	static function run(?s:String) {
		if (s == null) return;
		now(() -> s.length);
		later(
			() -> s.length);
	}
	static function main() run("a");
}
