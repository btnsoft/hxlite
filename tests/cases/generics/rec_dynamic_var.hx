class Main {
	static function main() {
		var l:Dynamic = {v: 1, next: {v: 2}};
		var h = l;
		h = h.next;
		trace(h.v);
	}
}
