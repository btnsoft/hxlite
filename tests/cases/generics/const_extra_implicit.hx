import haxe.macro.Context;

class Main {
	macro static function check() {
		try {
			Context.typeExpr(macro Bad.Invalid);
		} catch (e:haxe.macro.Expr.Error) {
			// Give the error on the generated field type a source location.
			Context.error(e.message, Context.currentPos());
		}
		return macro null;
	}

	static function main() {
		check();
	}
}
