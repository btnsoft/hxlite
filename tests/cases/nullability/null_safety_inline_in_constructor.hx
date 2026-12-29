@:nullSafety class Box {
	final size:Int;
	var used:Int;

	public function new() {
		size = 3;
		reset();
		trace(used + size);
	}

	inline function reset() {
		used = size + 1;
	}
}

class Main {
	static function main() {
		new Box();
	}
}
