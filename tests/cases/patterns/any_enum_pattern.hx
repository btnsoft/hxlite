class Main {
	static function main() {
		var x:Any = 1;
		switch x {
			case []: trace("empty");
			case _: trace("other");
		}
	}
}
