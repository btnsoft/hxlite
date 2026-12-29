class Main {
	@:generic static function same<T>(a:T):T return a;
	static function f() return g();
	static function g() { same(f); return 1; }
	static function main() {
		trace(same({a: null}), same({a: []}), same([{a: null}]), same(x -> 1) != null, f());
	}
}
