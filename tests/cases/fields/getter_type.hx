class Box {
	public var size(get, never):Int;

	public function new() {}

	function get_size():String { return "3"; }
}

class Main {
	static function main() {
		trace(new Box());
	}
}
