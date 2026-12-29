import haxe.macro.Context;
class Main {
	static macro function f() {
		var t = macro class Y {};
		Context.defineType(t);
		Context.defineType(t);
		return macro 1;
	}
	static function main() f();
}
