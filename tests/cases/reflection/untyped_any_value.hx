class Main {
	static var n = 1;
	static function f():Int { untyped return "text"; }
	static function main() {
		var x = 1;
		untyped x = "a";
		trace(x);
		var a = [1, 2];
		untyped a[0] = "b";
		trace(a);
		var o = {b: 1};
		untyped o.b = [true];
		trace(o, f());
		untyped n = "later";
		trace(n);
		untyped { var y:Array<Int> = "z"; trace(y); }
		trace(untyped true ? 1 : "c");
	}
}
