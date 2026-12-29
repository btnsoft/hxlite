@:haxe.warning("-WDeprecated")
class T {
	@:final public var s:Int;
	public function new() s = 1;
}
class Main {
	static function main() {
		var t = new T();
		t.s = 2;
	}
}
