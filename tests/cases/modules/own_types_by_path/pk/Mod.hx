package pk;

class Mod {}
class Side extends pk.Base {
	public static var count = 3;
}
class Base {
	public var n = 4;
	public function new() {}
}
enum Kind { A; B(i:Int); }
