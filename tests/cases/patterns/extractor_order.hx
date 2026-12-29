enum N { U(v:Int); B(o:String, a:N, b:N); T(a:N, b:N, c:N); }
class Main {
	static var seen = [];
	static function e(n:N):Int { seen.push(Std.string(n)); return Std.string(n).length; }
	static function w(n:Int, v:Bool):Bool { seen.push("" + n); return v; }
	static function first(n:N) return switch n { case B(o, e(_) => a, e(_) => b): '$o$a$b'; case _: "z"; }
	static function moved(n:N) return switch n {
		case T(e(_) => a, U(0), e(_) => b): "p";
		case T(e(_) => a, e(_) => b, e(_) => c): '$a$b$c';
		case _: "z";
	}
	static function guarded(n:N) return switch n {
		case B("+", a, e(_) => 4) if (seen.length > 1): "p";
		case B(o, e(_) => a, e(_) => b): '$o$a$b';
		case _: "z";
	}
	/* both answers lead to the same place, or nothing is left to ask: the extractor does not run */
	static function settled(x:Bool) return switch x { case w(1, _) => false: 1; case w(2, _) => (false | true): 2; }
	static function unneeded(a:Bool, b:String) return switch [a, b] { case [_, "ab"]: 0; case [w(3, _) => true, "ab"]: 1; case _: 2; }
	static function show(r:Any) { trace(r, seen); seen = []; }
	static function main() {
		for (x in [U(1), B("+", U(1), U(23)), B("-", U(0), U(0)), T(U(1), U(23), U(456)), T(U(0), U(0), U(456))]) {
			show(first(x));
			show(moved(x));
			show(guarded(x));
		}
		for (x in [true, false]) {
			show(settled(x));
			show(unneeded(x, "ab"));
			show(unneeded(x, "c"));
		}
	}
}
