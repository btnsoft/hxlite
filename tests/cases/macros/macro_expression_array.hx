import haxe.macro.Expr;
class Main {
	macro static function count(all:Array<Expr>) return macro $v{all.length};
	macro static function rest(...all:Expr) return macro $v{all.length};
	static function main() {
		trace(count([1, "a"]), count(1, 2));
		trace(rest([1, "a"]), rest(1, 2, "c"));
	}
}
