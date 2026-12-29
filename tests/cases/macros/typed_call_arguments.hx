abstract Meters(Int) from Int {
	public function add(n:Int, ?scale:Int):Int
		return this + n * (scale == null ? 1 : scale);
}

class Box {
	public function new(?a:Int, ?b:String) {}
}

class Main {
	static function open(a:Int, ?b:String, c = 3) {}

	static function main() {
		var d:Dynamic = 1, s = "s", list = [1], f:(Int, ?String) -> Void = null, m:Meters = 2;
		Sys.println(M.tree(open(1)));
		Sys.println(M.tree(open(1, "x", 4)));
		Sys.println(M.tree(f(1)));
		Sys.println(M.tree(m.add(1)));
		Sys.println(M.tree(new Box()));
		Sys.println(M.tree(new Box(1)));
		Sys.println(M.tree(s + d));
		Sys.println(M.tree(s + list + 1));
		Sys.println(M.tree(s + null));
		Sys.println(M.tree(s + 1.5));
	}
}
