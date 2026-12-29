enum Kind { Used; Other; Pair(a:Int, b:Int); }
enum abstract Code(Int) { var One = 1; var Two = 2; }
class Main {
	static function name(k:Kind) return switch k { case Used: "used"; case Pair(_First, __2): _First + "," + __2; case __TOther: "caught " + __TOther; }
	static function code(c:Code) return switch c { case One: "one"; case _REST: "rest " + _REST; }
	static function main() {
		var _Local = 7;
		Sys.println(name(Used) + " " + name(Pair(3, 4)) + " " + name(Other));
		Sys.println(code(One) + " " + code(Two));
		Sys.println(switch [1, 2] { case [_A, 2] if (_A > 0): "array " + _A; case _: "none"; });
		Sys.println(switch {a: 5} { case {a: _9x}: "field " + _9x; });
		Sys.println((switch 4 { case _Local: "new name " + _Local; }) + " " + _Local);
		Sys.println(switch 3 { case _ * 2 => _Twice: "twice " + _Twice; });
	}
}
