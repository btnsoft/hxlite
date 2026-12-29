class C { public function new() {} }
class Main {
	function new() {}
	function m<T:C>(a:T) return "m";
	static function f<T:C>(a:T) return 5;
	static function main() {
		var h:Int->Int = f, k:String->String = new Main().m;
		Sys.println([h(1), f.bind(1)(), (f)(1)].concat([1, 2].map(f)));
		Sys.println(k(""));
	}
}
