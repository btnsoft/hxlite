class Main {
	static function dyn():Dynamic return {c: []};
	static function main() {
		var r = dyn();
		r.c.push(r);
		trace(r.c.length);
	}
}
