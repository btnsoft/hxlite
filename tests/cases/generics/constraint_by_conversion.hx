abstract Meters(Float) to Float { public function new(v) this = v; }
class Main {
	static function pick<T, A:T>(a:A, b:T):A return a;
	static function main() {
		trace(pick(1.5, new Meters(2)));
	}
}
