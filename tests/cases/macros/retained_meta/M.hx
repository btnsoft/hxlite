import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

class M {
	/* The metadata in front of expressions, as the typed tree has it. */
	public static macro function metas(e:Expr):Expr {
		var found = [];
		function look(e:TypedExpr) {
			switch e.expr {
				case TMeta(m, _): found.push(m.name + (m.params.length > 0 ? "(" + haxe.macro.ExprTools.toString(m.params[0]) + ")" : ""));
				case _:
			}
			haxe.macro.TypedExprTools.iter(e, look);
		}
		look(Context.typeExpr(e));
		return macro $v{found.join(" ")};
	}
}
