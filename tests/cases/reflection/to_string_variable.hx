class P { public function new() {} public dynamic function toString() return "dyn"; }
class Q { public function new() {} public var toString:Void->String; }
class R { public function new() {} var toString:String = "s"; }
class Main {
	static function main() {
		var p = new P();
		Sys.println([p]);
		p.toString = () -> "z";
		Sys.println('$p ' + p + Std.string(p));
		var q = new Q();
		try Sys.println(q) catch (e) Sys.println(e.message);
		q.toString = () -> "q";
		Sys.println({a: q});
		try Sys.println(new R()) catch (e) Sys.println(e.message);
		try Sys.println({toString: 5}) catch (e) Sys.println(e.message);
		try Sys.println({toString: null}) catch (e) Sys.println(e.message);
		Sys.println({toString: () -> 7});
	}
}
