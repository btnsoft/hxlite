class Main {
	static function first(v:Int) {
		static var kept = v;
		return kept;
	}

	static function second():Int {}

	static function main() first(1);
}
