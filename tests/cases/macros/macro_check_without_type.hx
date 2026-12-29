class Main {
	static macro function f()
		return {expr: ECheckType(macro 1, null), pos: haxe.macro.Context.currentPos()};
	static function main() f();
}
