import haxe.macro.Expr;

class Main {
	macro static function count(e:Expr):Expr
		return macro 1;

	static function main() {
		trace(count([unknown, "a"]));
		trace(count([1, "a"]));
	}
}
