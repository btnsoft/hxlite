class I { public var i = 0; public function new() {} }
class Main {
	static function main() {
		var a = inline new I();
		trace(a);
	}
}
