class Main {
	static function main() {
		var a = First.one;
		Order.step("main");
		var b = new Second();
		var c = b.value;
		Order.step("main 2");
		First.late = 2;
		Order.step("main 3");
		First.method();
		Sys.println(Order.list());
	}
}

class First {
	public static final one:Int = Order.step("one");
	public static var late:Int = Order.step("late");
	public static var loop:Int = {
		Order.step("loop");
		loop > 0 ? 1 : 2;
	}

	public static function method():Void {
		Order.step("method");
		var x = loop;
	}
}

class Second {
	public var value:Int = Order.step("value");

	public function new() {}
}
