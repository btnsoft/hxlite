class Main {
	static function f(a:Int, ?b:String, ...r:Int) return '$a $b $r';
	static function n(...r:Int) return r.length;
	static function main() {
		Sys.println(f.bind(1, "x")());
		Sys.println(f.bind(1, "x")(4, 5));
		Sys.println(f.bind(_, "x")(1));
		Sys.println(n.bind()(1, 2, 3) + n.bind()());
		var g = (a:Int, ...r:String) -> a + r.length;
		Sys.println(g.bind(1)("a", "b"));
	}
}
