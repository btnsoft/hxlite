class Main {
	static function load():Dynamic return {v: 1, next: {v: 2, next: null}};
	static function main() {
		var c = load(), s = 0;
		do { s += c.v; c = c.next; } while (c != null);
		trace(s);
	}
}
