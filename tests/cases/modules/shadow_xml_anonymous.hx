class Main {
	macro static function emit(e) return macro 1;

	static function main() {
		trace(emit(<a b={1} />));
		trace(emit(<(tag) />));
	}
}
