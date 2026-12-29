class Main {
	static function f() {
		try throw new haxe.Exception("x") catch (e) {
			Sys.println("" + e.stack);
			Sys.println('${e.stack}');
			trace(e.stack);
		}
	}
	static function main() f();
}
