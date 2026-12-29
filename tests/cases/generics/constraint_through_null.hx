class Main {
	static function pick<T, A:Null<T>>(a:A, b:T):A return a;
	static function main() {
		trace(pick("a", 2));
	}
}
