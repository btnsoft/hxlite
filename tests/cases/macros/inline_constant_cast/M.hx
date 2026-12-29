import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

using haxe.macro.Tools;

class M {
	/* The typed tree on one line, constants with the cast around them. */
	public static macro function tree(e:Expr):Expr
		return macro $v{text(Context.typeExpr(e))};

	/* The constants of the first switch. */
	public static macro function values(e:Expr):Expr {
		var found = [];
		function look(e:TypedExpr):Void
			switch e.expr {
				case TSwitch(_, cases, _): for (c in cases) for (v in c.values) found.push(text(v));
				case _: haxe.macro.TypedExprTools.iter(e, look);
			}
		look(Context.typeExpr(e));
		return macro $v{found.join(", ")};
	}

	#if macro
	static function text(e:TypedExpr):String
		return switch e.expr {
			case TConst(TString(s)): "\"" + s + "\"";
			case TConst(TInt(i)): "" + i;
			case TConst(TFloat(s)): s;
			case TConst(TBool(b)): "" + b;
			case TConst(TNull): "null";
			case TLocal(v): v.name;
			case TCast(a, _): "cast " + text(a);
			case TParenthesis(a) | TMeta(_, a): text(a);
			case TBinop(_, a, b): "(" + text(a) + " . " + text(b) + ")";
			case TCall({expr: TField(_, FStatic(_, _.get() => f))}, l): f.name + "(" + l.map(text).join(", ") + ")";
			case TCall(_, l): "call(" + l.map(text).join(", ") + ")";
			case TNew(_.get() => c, _, l): "new " + c.name + "(" + l.map(text).join(", ") + ")";
			case TBlock(l): l.map(text).join("; ");
			case TVar(v, a): v.name + " = " + text(a);
			case _: e.expr.getName();
		}
	#end
}
