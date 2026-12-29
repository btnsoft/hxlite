import haxe.macro.Context;
import haxe.macro.Expr;

using haxe.macro.Tools;

class M {
	/* The bodies of constructors nobody wrote. */
	public static macro function constructors(types:Array<Expr>):Expr {
		var lines = [];
		for (e in types) {
			var type = switch Context.getType(e.toString()) {
				case TInst(t, _): t.get();
				case _: throw "no class";
			}
			var body = type.constructor.get().expr();
			lines.push(type.name + ": " + Context.getTypedExpr(body).toString());
		}
		return macro $v{lines};
	}
}
