class Main {
	static function link(a, b) {
		a.next = b;
		b.next = a;
	}
	static function main() trace(1);
}
