class Main {
	static macro function f()
		return {expr: ESwitch(macro 1, [{values: null}], null), pos: haxe.macro.Context.currentPos()};
	static function main() f();
}
