class Main {
	static macro function f() {
		f(
			macro
				1);
		return macro null;
	}
	static function main() f();
}
