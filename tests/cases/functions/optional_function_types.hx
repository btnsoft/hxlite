class Main {
	static function call(f:(?Int)->String, g:(?Int)->(?String)->Int) return f() + f(4) + g();
	static function main() Sys.println(call((?x) -> "<" + x + ">", (?a, ?b) -> a == null ? 7 : 8));
}
