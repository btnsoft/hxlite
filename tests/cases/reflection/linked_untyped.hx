class Main {
	static function load():Dynamic return {v: 1, next: {v: 2, next: {v: 3, next: null}}, kids: []};
	static function last(n) {
		n = n.next;
		return n.v;
	}
	static function own(n) return n.next == n;
	static function pair(a, b) {
		a = b.next;
		b = a;
		return b.v;
	}
	static function main() {
		var h = load();
		h = h.next;
		trace(h.v);
		var c = load(), sum = 0;
		do {
			sum += c.v;
			c = c.next;
		} while (c != null);
		trace(sum, last(load()), own(load()), pair(load(), load()));
		var r = load(), n = r.next;
		r = n;
		r.v = 20;
		trace(r.v, n.v, r.next == r, r.next.v);
		var step = () -> r = r.next;
		step();
		trace(r.v);
		var d:Dynamic = {};
		d.self = d;
		var e = d;
		trace(e.self == e, e.self != e);
	}
}
