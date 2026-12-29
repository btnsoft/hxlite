class Main {
	static function sp(s:String, n:Int) { Sys.print("<" + n + ">"); return s == null ? [] : s.split(","); }
	static function a(s:String) return switch (s) { case null: "null"; case sp(_, 1) => [x, y]: x + y; default: "default"; }
	static function b(s:String) return switch (s) { case "q": "Q"; case sp(_, 1) => [x, y]: x + y; default: "default"; }
	static function c(s:String) return switch (s) { case sp(_, 1) => [x, y]: x + y; case null: "null"; default: "default"; }
	static function d(s:String) return switch (s) { case "q": "Q"; case sp(_, 1) => [x, y]: x + y; case sp(_, 2) => [x]: x; case null: "null"; default: "default"; }
	static function e(s:String) return switch (s) { case null: "null"; case "q": "Q"; case sp(_, 1) => [x, y]: x + y; case sp(_, 2) => [x]: x; default: "default"; }
	static function f(s:String, t:String) return switch [s, t] { case [null, _]: "null"; case ["q", null]: "Q"; case [_, sp(_, 1) => [x, y]]: x + y; case [sp(_, 2) => [x], _]: x; default: "default"; }
	static function g(s:String) return switch (s) { case null | "z": "null"; case sp(_, 1) => [x, y]: x + y; default: "default"; }
	static function h(s:String) return switch (s) { case v = null: "null" + v; case sp(_, 1) => [x, y]: x + y; default: "default"; }
	static function main() {
		for (s in [null, "q", "a,b", "c", "z"]) {
			for (r in [a, b, c, d, e, g, h]) Sys.println(r(s));
			for (t in [null, "q", "a,b", "c"]) Sys.println(f(s, t));
		}
	}
}
