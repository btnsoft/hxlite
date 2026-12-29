class Main {
	static function f(a:Any, ?b:Null<Any>) return (a : Dynamic).length;
	static function main() {
		var a:Any = [1, "a", null];
		trace(a, f([1.5, true]), f([1], [1, "b"]));
		trace(cast {"ab";}.length, cast switch 1 { case _: "abc"; }.length + 1);
	}
}
