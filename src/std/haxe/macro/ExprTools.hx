package haxe.macro;

import haxe.macro.Expr;

class ExprTools {
	static public function toString(e:Expr):String return new Printer().printExpr(e);

	/* Calls f on every direct child expression. */
	static public function iter(e:Expr, f:Expr->Void):Void {
		map(e, c -> { f(c); c; });
	}

	static inline function opt(e:Null<Expr>, f:Expr->Expr):Expr return e == null ? null : f(e);

	static function mapFunction(fn:Function, f:Expr->Expr):Function
		return {
			params: fn.params,
			ret: fn.ret,
			args: [for (a in fn.args) {name: a.name, opt: a.opt, type: a.type, value: opt(a.value, f), meta: a.meta}],
			expr: opt(fn.expr, f)
		};

	/* Copy of e whose direct children are replaced by f. */
	static public function map(e:Expr, f:Expr->Expr):Expr {
		inline function all(l:Array<Expr>) return [for (x in l) f(x)];
		return {
			pos: e.pos,
			expr: switch e.expr {
				case EConst(_) | EBreak | EContinue: e.expr;
				case EArray(a, b): var x = f(a); EArray(x, f(b));
				case EBinop(op, a, b): var x = f(a); EBinop(op, x, f(b));
				case EField(a, n, k): EField(f(a), n, k);
				case EParenthesis(a): EParenthesis(f(a));
				case EObjectDecl(fl): EObjectDecl([for (o in fl) {field: o.field, expr: f(o.expr), quotes: o.quotes}]);
				case EArrayDecl(l): EArrayDecl(all(l));
				case ECall(a, l): var x = f(a); ECall(x, all(l));
				case ENew(t, l): ENew(t, all(l));
				case EUnop(op, p, a): EUnop(op, p, f(a));
				case EVars(vl):
					EVars([for (v in vl) {
						name: v.name, namePos: v.namePos, type: v.type, expr: opt(v.expr, f), isFinal: v.isFinal, isStatic: v.isStatic, meta: v.meta
					}]);
				case EFunction(k, fn): EFunction(k, mapFunction(fn, f));
				case EBlock(l): EBlock(all(l));
				case EFor(a, b): var x = f(a); EFor(x, f(b));
				case EIf(a, b, c): var x = f(a); var y = f(b); EIf(x, y, opt(c, f));
				case EWhile(a, b, n): var x = f(a); EWhile(x, f(b), n);
				case ESwitch(a, cl, d):
					var x = f(a);
					var cs = [for (c in cl) {values: all(c.values), guard: opt(c.guard, f), expr: opt(c.expr, f)}];
					ESwitch(x, cs, d == null || d.expr == null ? d : f(d));
				case ETry(a, cl): var x = f(a); ETry(x, [for (c in cl) {name: c.name, type: c.type, expr: f(c.expr)}]);
				case EReturn(a): EReturn(opt(a, f));
				case EUntyped(a): EUntyped(f(a));
				case EThrow(a): EThrow(f(a));
				case ECast(a, t): ECast(f(a), t);
				case EDisplay(a, k): EDisplay(f(a), k);
				case ETernary(a, b, c): var x = f(a); var y = f(b); ETernary(x, y, f(c));
				case ECheckType(a, t): ECheckType(f(a), t);
				case EMeta(m, a): EMeta(m, f(a));
				case EIs(a, t): EIs(f(a), t);
			}
		};
	}

	/* Value of a constant expression. */
	static public function getValue(e:Expr):Dynamic {
		return switch e.expr {
			case EConst(CInt(v, _)): Std.parseInt(v);
			case EConst(CFloat(v, _)): Std.parseFloat(v);
			case EConst(CString(s, _)): s;
			case EConst(CIdent("true")): true;
			case EConst(CIdent("false")): false;
			case EConst(CIdent("null")): null;
			case EParenthesis(a) | EUntyped(a) | EMeta(_, a): getValue(a);
			case EObjectDecl(fl):
				var o = {};
				for (x in fl) Reflect.setField(o, x.field, getValue(x.expr));
				o;
			case EArrayDecl(l): [for (x in l) getValue(x)];
			case EIf(c, a, b) | ETernary(c, a, b): getValue(c) ? getValue(a) : b == null ? null : getValue(b);
			case EUnop(op, false, a):
				var v:Dynamic = getValue(a);
				switch op {
					case OpNot: !v;
					case OpNeg: -v;
					case OpNegBits: ~v;
					case _: throw 'Unsupported expression: $e';
				}
			case EBinop(op, a, b):
				var x:Dynamic = getValue(a), y:Dynamic = getValue(b);
				switch op {
					case OpAdd: x + y;
					case OpSub: x - y;
					case OpMult: x * y;
					case OpDiv: x / y;
					case OpMod: x % y;
					case OpEq: x == y;
					case OpNotEq: x != y;
					case OpLt: x < y;
					case OpLte: x <= y;
					case OpGt: x > y;
					case OpGte: x >= y;
					case OpOr: x | y;
					case OpAnd: x & y;
					case OpXor: x ^ y;
					case OpBoolAnd: x && y;
					case OpBoolOr: x || y;
					case OpShl: x << y;
					case OpShr: x >> y;
					case OpUShr: x >>> y;
					case _: throw 'Unsupported expression: $e';
				}
			case _: throw 'Unsupported expression: $e';
		}
	}
}

class ExprArrayTools {
	static public function map(el:Array<Expr>, f:Expr->Expr):Array<Expr> return [for (e in el) f(e)];
	static public function iter(el:Array<Expr>, f:Expr->Void):Void for (e in el) f(e);
}
