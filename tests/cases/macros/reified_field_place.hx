class Main {
	macro static function m(e) {
		return macro $e.toUpperCase().bar;
	}
	static function main() {
		trace(m("a"));
	}
}
