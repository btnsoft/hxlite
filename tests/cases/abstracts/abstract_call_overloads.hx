abstract A(Int) from Int {
	@:op(a()) function f():Int return 1;
	@:op(a()) function g(x:Int):Int return 2;
	@:op(a()) function h(x:String):Int return 3;
	@:op(a()) function k(x:Int, ?y:String):Int return 4;
	@:op(a()) static function s(a:A, x:Bool):String return 'static $x';
}
class Main {
	static function main() {
		var a:A = 1;
		Sys.println([a(), a(1), a("s"), a(1, "x")]);
		Sys.println(a(true));
		Sys.println((5 : A)("t"));
	}
}
