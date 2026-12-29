abstract Cell(Int) from Int {
	public var v(get, set):Int;
	function get_v() return this;
	inline function set_v(x) return this = x;
	inline function init() this = 7;
	@:op(a.b) function read(n:String):String return n;
}
abstract Made(Int) { public function new() { init(); } inline function init() this = 7; public function get() return this; }
abstract Any2(Dynamic) from Dynamic { public function kind(x:Any) return switch x { case 1: "one"; case "a": "letter"; case _: "?"; } }
class Holder { public var c:Cell = 1; public function new() {} }
class Main {
	static var a:Cell = 1;
	static function main() {
		a.v += 2;
		trace(a.v);
		var l:Array<Cell> = [1];
		l[0].v += 3;
		trace(l[0].v);
		var h = new Holder();
		h.c.v *= 9;
		h.c.v++;
		trace(h.c.v);
		trace(a.other);
		trace(new Made().get());
		var k:Any2 = null;
		trace(k.kind(1) + k.kind("a") + k.kind(null));
	}
}
