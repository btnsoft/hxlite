class Pair<A, B> {
	public function new(a:A, b:B) {}
}

abstract Pick<T>(Pair<T, String>) from Pair<T, String> {
	@:from static function wrap<T>(value:T):Pick<T>
		return cast value;
}

class Main {
	static function take<T>(v:Pick<T>) {}

	static function main()
		take(new Pair(1, 1));
}
