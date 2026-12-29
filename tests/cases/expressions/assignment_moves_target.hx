class C { public var v = 1; public var n:C; public function new() {} }
class S { public static var s = {x: 1}; }
class Main {
	static function main() {
		var a = {x: 1}, b = a;
		b.x = (b = {x: 100}).x + 1;
		trace(a, b);
		var k = S.s;
		S.s.x = {S.s = {x: 9}; 3;};
		trace(k, S.s);
		var s = new C(), old = s;
		s.v = {s = new C(); 7;};
		trace(old.v, s.v);
		s.n = new C();
		var i = 0;
		s.v = i = 4;
		trace(s.v, i);
	}
}
