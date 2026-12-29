class Base { public function new() {} }
class Child extends Base {}
class Main {
	static macro function type(e) return macro $v{haxe.macro.TypeTools.toString(haxe.macro.Context.typeof(e))};
	static function main() {
		trace(type(true ? (null : Child) : (null : Base)));
		trace(type(true ? (null : Int) : 1));
		trace(type([(null : Int), 2.5]));
		trace(type((null : String) ?? "a"));
	}
}
