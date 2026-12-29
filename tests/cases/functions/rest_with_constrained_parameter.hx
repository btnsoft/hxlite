class Main {
	static function pick<T, A:Null<T>>(a:A, ...b:T):T return b[0];
	static function main() { trace(pick("a", 2)); }
}
