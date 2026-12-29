class Main {
	static function count(...items:Int) return items.length;

	static function main() {
		trace(count(...[2, 3]));
		trace(count(
			2.5,
			...[2, 3]));
	}
}
