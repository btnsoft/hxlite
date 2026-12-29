@:native("Shared") class Real {
	public static var count = 5;
	public var tag = 9;
	public function new() {}
	public static function twice(n:Int) return n * 2;
	public function seven() return 7;
	function get_size() return 4;
	public var size(get, never):Int;
}
@:native("Shared") extern class View {
	public static var count:Int;
	public var tag:Int;
	public function new():Void;
	public static function twice(n:Int):Int;
	public function seven():Int;
	public var size(get, never):Int;
}
class Main {
	static function main() {
		var v = new View();
		Sys.println([v.tag, v.seven(), v.size, View.twice(4), View.count].join(" "));
		View.count = 8;
		Sys.println(Real.count + " " + Std.isOfType(v, Real));
	}
}
