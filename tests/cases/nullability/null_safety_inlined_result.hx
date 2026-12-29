@:nullSafety class List {
	final items:Array<String> = ["a"];

	public var first(get, never):Null<String>;

	public function new() {}

	inline function get_first():Null<String>
		return items[0];

	public function size():Int
		return first.length;
}

class Main {
	static function main() {
		trace(new List().size());
	}
}
