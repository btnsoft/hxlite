class Box { public var v(null, default):Int = 1; public function new() {} }
class Main {
	static function main() {
		var b = new Box();
		b.v = 2;
		b.v += 1;
	}
}
