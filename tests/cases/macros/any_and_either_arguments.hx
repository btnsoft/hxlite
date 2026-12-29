class Main {
	static function main() {
		Sys.println(M.any("a"));
		Sys.println(M.any(3));
		Sys.println(M.either("a"));
		Sys.println(M.either(1 + 2));
		Sys.println(M.loose("a"));
	}
}
