class Single {
	public var v = 3;
	public function new() {}
}
class UInt {
	public static var name = "mine";
}
class Main {
	static function main() {
		var s = new Single();
		trace(s.v, UInt.name);
	}
}
