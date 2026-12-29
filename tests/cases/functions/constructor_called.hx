class A { public function new() {} }
class Main {
	static function main() {
		var make = A.new;
		trace(make() != null);
		A.new();
	}
}
