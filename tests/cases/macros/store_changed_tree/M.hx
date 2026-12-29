import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

using haxe.macro.TypedExprTools;

class M {
	/* Changes a function in place. */
	public static macro function inFunction(e:Expr):Expr {
		var body = Context.typeExpr(e), f = Context.typeExpr(macro function() {});
		switch f.expr {
			case TFunction(code): code.expr = {expr: TBlock([body]), pos: body.pos, t: body.t};
			case _:
		}
		return Context.storeTypedExpr(f);
	}

	public static macro function hoist(e:Expr):Expr {
		var front = [];
		function walk(e:TypedExpr):TypedExpr {
			return switch e.expr {
				case TFunction(_): e;
				case TVar(v, value):
					front.push({expr: TVar(v, null), pos: e.pos, t: e.t});
					{expr: TBinop(OpAssign, {expr: TLocal(v), pos: e.pos, t: v.t}, walk(value)), pos: e.pos, t: v.t};
				case _: e.map(walk);
			}
		}
		var typed = walk(Context.typeExpr(e));
		return Context.storeTypedExpr({expr: TBlock(front.concat([typed])), pos: typed.pos, t: typed.t});
	}

	public static macro function twice(e:Expr):Expr {
		var stop = Context.typeExpr(e), yes = Context.typeExpr(macro true);
		function choose(e:Expr):Expr {
			var typed = Context.typeExpr(e);
			return Context.storeTypedExpr({expr: TIf(yes, typed, stop), pos: typed.pos, t: typed.t});
		}
		return macro ${choose(macro 1)} + ${choose(macro "a")};
	}

	public static macro function rebuild(e:Expr):Expr {
		function anew(e:TypedExpr):TypedExpr {
			var e = e.map(anew);
			return {expr: switch e.expr {
				case TConst(c): TConst(c);
				case TLocal(v): TLocal(v);
				case TTypeExpr(m): TTypeExpr(m);
				case d: d;
			}, pos: e.pos, t: e.t};
		}
		return Context.storeTypedExpr(anew(Context.typeExpr(e)));
	}
}
