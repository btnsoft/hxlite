/* The initializers of A come first; what they reach decides what is ready by then. */
class A {
	static function safe(f:() -> String):String return try f() catch (e:Dynamic) "null";
	public static var plain:String = try new Plain().f() catch (e:Dynamic) "null";
	public static var inlined:String = try new Inlined().f() catch (e:Dynamic) "null";
	public static var forced:String = try inline new Forced().f() catch (e:Dynamic) "null";
	public static var getter:String = try new Getter().p catch (e:Dynamic) "null";
	public static var nested:String = try new Nested().f() catch (e:Dynamic) "null";
	public static var item:Int = { var n = 0; for (i in [({kind: Two}:Item)]) n += i.bytes(); n; };
}
class Plain { public function new() {} public function f() return Zp.T[0]; }
class Inlined { public function new() {} public inline function f() return Zi.T[0]; }
class Forced { public function new() {} public function f() return Zf.T[0]; }
class Getter { public var p(get, never):String; public function new() {} inline function get_p() return Zg.T[0]; }
class Nested { public function new() {} inline function g() return Zn.T[0]; public inline function f() return g(); }
@:structInit class Item { public var kind:Kind; public inline function bytes() return 1 * kind.size(); }
enum abstract Kind(Int) { var One = 0; var Two = 1; static var SIZES = [4, 2]; public inline function size() return SIZES[this]; }
class Zp { public static var T = ["p"]; }
class Zi { public static var T = ["i"]; }
class Zf { public static var T = ["f"]; }
class Zg { public static var T = ["g"]; }
class Zn { public static var T = ["n"]; }
class Main { static function main() Sys.println([A.plain, A.inlined, A.forced, A.getter, A.nested, "" + A.item].join(" ")); }
