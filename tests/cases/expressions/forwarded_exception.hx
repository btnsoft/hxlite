import haxe.macro.Context;
class Main {
	static macro function f() {
		try Context.getType("Nope") catch (e:Dynamic) Context.error(Std.string(e), Context.currentPos());
		return macro 1;
	}
	static function main() f();
}
