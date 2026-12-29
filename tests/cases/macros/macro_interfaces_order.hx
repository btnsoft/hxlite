interface A {}
interface B {}
interface C {}
class All implements A implements B implements C {}

class Main {
	static function main() {
		trace(Look.interfaces("Main.All"));
	}
}
