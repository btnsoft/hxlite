import haxe.CallStack;
import haxe.Exception;
class A {
	public function new() {}
	public function m(x:Int) {
		if (x == 0) throw "deep";
		m(x - 1);
	}
	public static function s() { var f = () -> { new A().m(2); }; f(); }
	public function cs() return CallStack.callStack();
}
class Main {
	static function show(n:String, s:CallStack) { Sys.println(n + " " + s.length); for (i in 0...s.length) Sys.println("  " + s[i]); }
	static function thrower() throw new Exception("é" + "x");
	static function main() {
		show("empty", CallStack.exceptionStack());
		try A.s() catch (e:String) show("str", CallStack.exceptionStack());
		show("after", CallStack.exceptionStack());
		show("call", new A().cs());
		try thrower() catch (e) { show("exc", CallStack.exceptionStack()); show("e.stack", e.stack); Sys.println(e.details()); }
		try { try thrower() catch (e) throw e; } catch (e) show("rethrown", e.stack);
		try { try thrower() catch (e) throw new Exception("outer", e); } catch (e) { show("outer", e.stack); Sys.println(e.details()); }
		try { Reflect.callMethod(null, thrower, []); } catch (e) show("reflect", e.stack);
		var e = new Exception("made");
		show("made", e.stack);
	}
}
