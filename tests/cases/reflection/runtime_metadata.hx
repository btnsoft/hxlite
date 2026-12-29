import haxe.rtti.Meta;
@name("box") class Box {
	@made(1) public function new() {}
	@plain public var x:Int;
	@args(1, "two", [3]) public function f() {}
	@st static var s:Int;
	@:compileTime public var hidden:Int;
}
enum E { @first A; B; }
class Main {
	static function main() {
		var t:Dynamic = Meta.getType(Box);
		trace(t.name);
		var f:Dynamic = Meta.getFields(Box);
		trace(Reflect.field(f, "_").made);
		trace(f.x.plain == null, Reflect.hasField(f.x, "plain"));
		trace(f.f.args);
		trace(Reflect.hasField(f, "hidden"));
		trace(Reflect.fields(Meta.getStatics(Box)));
		var e:Dynamic = Meta.getFields(E);
		trace(Reflect.fields(e));
	}
}
