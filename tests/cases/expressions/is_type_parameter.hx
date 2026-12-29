class Main {
	static function f<T>(x:Dynamic, y:T) return x is T;
	static function main() {
		trace(f(1, 2));
	}
}
