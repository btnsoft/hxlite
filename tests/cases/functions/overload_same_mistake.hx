class A {
	public function new() {}
	public extern inline overload function f(a:Int->Void) {}
	public extern inline overload function f(a:String->Void) {}
}

class Main {
	static function main() {
		new A().f(function(x) {
			var q:Bool = 1;
		});
	}
}
