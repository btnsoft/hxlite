enum C { Red; Green; Blue; }
class Main {
	static function one(a:Null<C>) return switch a { case Red: "0"; case Blue, _: "1"; }
	static function two(a:Null<C>, b:Bool) return switch [a, b] { case [Green, _]: "0"; case [v, true | false]: "1" + v; }
	static function three(a:Null<Bool>, b:Int) return switch [a, b] { case [false | true, v]: "0" + v; }
	static function four(a:Null<Bool>, g:Bool) return switch a { case true: "0"; case false: "1"; case null if (g): "3"; }
	static function five(a:Null<Bool>) return switch a { case false: "0"; case true: "1"; case null: "2"; }
	static function six(a:String, b:Null<Bool>) return switch [a, b] { case ["a", _]: "0"; case ["", v = false]: "1" + v; case [_, _]: "2"; }
	static function main() {
		for (a in [null, Red, Green, Blue]) Sys.println(one(a) + two(a, true) + two(a, false));
		for (a in [null, true, false]) Sys.println([three(a, 1), four(a, true), four(a, false), five(a), six("", a), six("a", a), six("b", a)].join(" "));
	}
}
