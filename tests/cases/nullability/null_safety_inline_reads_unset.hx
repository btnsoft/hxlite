@:nullSafety class Box {
	var used:Int;

	public function new() {
		show();
		used = 1;
	}

	inline function show() {
		trace(used);
	}
}

class Main {
	static function main() {
		new Box();
	}
}
