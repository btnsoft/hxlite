import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

using haxe.macro.Tools;

class M {
	/* The typed tree on one line. */
	public static macro function tree(e:Expr):Expr
		return macro $v{text(Context.typeExpr(e))};

	#if macro
	static function text(e:TypedExpr):String
		return switch e.expr {
			case TConst(TInt(i)): "" + i;
			case TConst(TFloat(s)): s;
			case TConst(TString(s)): '"$s"';
			case TConst(TThis): "this";
			case TConst(_): "null";
			case TLocal(v): v.name;
			case TCast(a, _): "cast " + text(a) + ":" + (a.t.toString() != e.t.toString() ? e.t.followWithAbstracts().toString() : "same");
			case TParenthesis(a) | TMeta(_, a): text(a);
			case TBinop(_, a, b): "(" + text(a) + " . " + text(b) + ")";
			case TField(a, f): text(a) + "." + switch f {
					case FInstance(_, _, f) | FStatic(_, f) | FAnon(f) | FClosure(_, f): f.get().name;
					case FDynamic(name): name;
					case FEnum(_, f): f.name;
				}
			case TTypeExpr(t): "type";
			case TCall(f, l): text(f) + "(" + l.map(text).join(", ") + ")";
			case TNew(_.get() => c, _, l): "new " + c.name + "(" + l.map(text).join(", ") + ")";
			case TBlock(l): "{" + l.map(text).join("; ") + "}";
			case TVar(v, a): "var " + v.name + " = " + text(a);
			case _: e.expr.getName();
		}
	#end
}
