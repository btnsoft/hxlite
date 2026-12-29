class Main {
	static function again() {
		var x = again();
	}

	static function main() {
		var f:Null<Void> -> Void = null;
		trace(f == null);
	}
}
