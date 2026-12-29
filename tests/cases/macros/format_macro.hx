class Main {
	macro static function f(e:haxe.macro.Expr) return haxe.macro.Format.format(e);
	macro static function show(e:haxe.macro.Expr) return macro $v{haxe.macro.ExprTools.toString(haxe.macro.Format.format(e))};
	static function main() {
		var x = 3, y_2 = "q";
		trace(f("a${x}b"), f("$x"), f("$$x"), f("cost: $$5 $y_2 ${x + 1}!"), f(""), f("${x}${y_2}"), f("end$"), f("$1 {x}"), f("a$${x}"));
		trace(show("a${x}b")); trace(show("$x")); trace(show("$$x")); trace(show("a$$b $x-$y_2")); trace(show("")); trace(show("end$")); trace(show("${x}${y_2}")); trace(show("$1 {x}"));
	}
}
