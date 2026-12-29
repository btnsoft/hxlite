class Main {
	static function main() {
		trace(new Map().hi(), new List().hi(), Math.half(6));
		trace(Std.string(3), [1, 2].length);
	}
}

private class Map {
	public function new() {}
	public function hi() return "own map";
}

class List {
	public function new() {}
	public function hi() return "own list";
}

private class Math {
	public static function half(i:Int) return i >> 1;
}
