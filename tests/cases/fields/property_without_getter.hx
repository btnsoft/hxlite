class Box {
	public var full(default, null):Bool = true;
	public var size(get, never):Int;

	public function new() {}
}

class Main {
	static function main() {
		trace(new Box().full);
	}
}
