enum Expr<T> { Lit(i:Int):Expr<Int>; Flag(b:Bool):Expr<Bool>; }
enum Null2 { C(v:Null<Bool>); D; }
class Main {
	static function same<S>(a:Expr<S>, b:Expr<S>):S return switch [a, b] {
		case [Lit(x), Lit(y)]: x + y;
		case [Flag(x), Flag(y)]: x && y;
	}
	static function num(e:Expr<Int>) return switch e { case Lit(i): i; }
	static function rec(o:{a:Int}) return switch o { case {a: 1}: "one"; case null: "null"; default: "other"; }
	static function opt(e:Null2) return switch e { case C(null): "null"; case C(true): "t"; case C(false): "f"; case D: "d"; }
	static function main() {
		trace(same(Lit(3), Lit(4)));
		trace(same(Flag(true), Flag(false)));
		trace(num(Lit(9)));
		trace(rec(null) + rec({a: 1}) + rec({a: 5}));
		trace([C(null), C(true), C(false), D].map(opt));
	}
}
