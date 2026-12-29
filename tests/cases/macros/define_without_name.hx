import haxe.macro.Context;
class Main {
	static macro function f() {
		var t = macro class y {};
		Context.defineType(t);
		return macro 1;
	}
	static function main() f();
}
