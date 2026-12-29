class Main {
	macro static function m() {
		var name = "zip";
		return macro {$name: 2, a: 1};
	}
	static function main() {
		trace(m());
		var o = {$x: 1};
		trace(o);
	}
}
