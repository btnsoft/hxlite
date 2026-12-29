class Main {
	static function main() trace("never");
	static macro function unused(e) {
		return e + missing;
	}
}
