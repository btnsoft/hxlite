interface Shape {
	function scale(by:Int, about:Int):Float;
}

class Main implements Shape {
	static function main() {
		trace("x");
	}

	public function scale(by:Int):Float {
		return by;
	}
}
