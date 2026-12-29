class R { public var s:String; public function new(s:String, a = 5) this.s = s + a; }
class Main {
	static function main() {
		var f = R.new;
		Sys.println(f("a", null).s + f("a", 7).s + R.new.bind("x", _)(3).s + R.new.bind("x")(4).s);
	}
}
