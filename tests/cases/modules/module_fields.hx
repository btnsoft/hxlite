import p.M;
import p.N as Q;
var a = f("a");
class First { static var c = f("First"); static function f(s) { trace(s); return 1; } }
var b = f("b");
function f(s) { trace(s); return 1; }
class Main {
	static var c = f("Main");
	static function main() {
		trace(p.M.a, M.c, L.a, Main.b, Q.a);
		L.a = 7;
		trace(L.a++, L.a);
	}
}
class Last { static var c = f("Last"); }
