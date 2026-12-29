class P {
	public static var s = 1;
	public var x = 1;
	public function new() {}
	public function m() return 3;
}
class Main {
	static function main() {
		var p = new P();
		Reflect.setField(p, "nope", 5);
		Reflect.setProperty(p, "nope", 5);
		Reflect.setField(P, "nope", 5);
		Reflect.setField(p, "m", () -> 9);
		Reflect.setField(p, "x", 7);
		Reflect.setField(P, "s", 8);
		trace(Reflect.field(p, "nope"), p.m(), p.x, P.s);
		trace(haxe.Unserializer.run("cy1:Py1:xi4y3:oldi5g").x);
		trace(Reflect.hasField("abc", "length"), Reflect.hasField([1], "length"));
	}
}
