class Main {
	static function depth(n) return n == null ? 0 : 1 + depth(n.next);
	static function main() {}
}
