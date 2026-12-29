package haxe.macro;

import haxe.macro.Expr;
import haxe.macro.Type;

class TypedExprTools {
	static function with(e:TypedExpr, def:TypedExprDef, ?t:Type):TypedExpr
		return {expr: def, pos: e.pos, t: t == null ? e.t : t};

	static public function map(e:TypedExpr, f:TypedExpr->TypedExpr):TypedExpr
		return mapWithType(e, f, t -> t, v -> v);

	static public function mapWithType(e:TypedExpr, f:TypedExpr->TypedExpr, ft:Type->Type, fv:TVar->TVar):TypedExpr {
		function opt(x:Null<TypedExpr>) return x == null ? null : f(x);
		function all(l:Array<TypedExpr>) return [for (x in l) f(x)];
		return with(e, switch e.expr {
			case TConst(_) | TBreak | TContinue | TTypeExpr(_) | TIdent(_): e.expr;
			case TLocal(v): TLocal(fv(v));
			case TArray(a, b): TArray(f(a), f(b));
			case TBinop(op, a, b): TBinop(op, f(a), f(b));
			case TField(a, fa): TField(f(a), fa);
			case TParenthesis(a): TParenthesis(f(a));
			case TObjectDecl(l): TObjectDecl([for (x in l) {name: x.name, expr: f(x.expr)}]);
			case TArrayDecl(l): TArrayDecl(all(l));
			case TCall(a, l): TCall(f(a), all(l));
			case TNew(c, ps, l): TNew(c, ps, all(l));
			case TUnop(op, post, a): TUnop(op, post, f(a));
			case TFunction(fn): TFunction({args: [for (a in fn.args) {v: fv(a.v), value: a.value}], t: ft(fn.t), expr: f(fn.expr)});
			case TVar(v, a): TVar(fv(v), opt(a));
			case TBlock(l): TBlock(all(l));
			case TFor(v, a, b): TFor(fv(v), f(a), f(b));
			case TIf(a, b, c): TIf(f(a), f(b), opt(c));
			case TWhile(a, b, n): TWhile(f(a), f(b), n);
			case TSwitch(a, cl, d): TSwitch(f(a), [for (c in cl) {values: all(c.values), expr: f(c.expr)}], opt(d));
			case TTry(a, cl): TTry(f(a), [for (c in cl) {v: fv(c.v), expr: f(c.expr)}]);
			case TReturn(a): TReturn(opt(a));
			case TThrow(a): TThrow(f(a));
			case TCast(a, m): TCast(f(a), m);
			case TMeta(m, a): TMeta(m, f(a));
			case TEnumParameter(a, ef, i): TEnumParameter(f(a), ef, i);
			case TEnumIndex(a): TEnumIndex(f(a));
		}, ft(e.t));
	}

	static public function iter(e:TypedExpr, f:TypedExpr->Void):Void
		map(e, x -> {
			f(x);
			x;
		});

	#if macro
	static public function toString(t:TypedExpr, ?pretty = false):String return pretty ? TypedText.source(t, "") : TypedText.tree(t, "");

	static function hint(t:Type):Null<ComplexType> return Context.toComplexType(t);
	static function basePath(m:ModuleType):{pack:Array<String>, name:String, module:String}
		return switch m {
			case TClassDecl(c): cast c.get();
			case TEnumDecl(e): cast e.get();
			case TTypeDecl(t): cast t.get();
			case TAbstract(a): cast a.get();
		}
	static function modulePath(b:{pack:Array<String>, name:String, module:String}):ComplexType {
		var name = b.module == null ? b.name : b.module.split(".").pop();
		return TPath(name == b.name ? {pack: b.pack, name: name, params: []} : {pack: b.pack, name: name, params: [], sub: b.name});
	}
	static function metadata(v:TVar):Metadata return v.meta == null ? [] : v.meta.get();
	static function pathExpr(b:{pack:Array<String>, name:String, module:String}, pos:Position):Expr {
		var parts = b.module == null ? b.pack.concat([b.name]) : b.module.split(".");
		if (b.module != null && parts[parts.length - 1] != b.name) parts.push(b.name);
		return MacroStringTools.toFieldExpr(parts, pos);
	}

	/* Rebuilds syntax from a typed tree. */
	@:allow(haxe.macro.Context)
	static function toExpr(e:TypedExpr):Expr {
		function mk(d:ExprDef):Expr return {expr: d, pos: e.pos};
		function opt(x:Null<TypedExpr>) return x == null ? null : toExpr(x);
		function all(l:Array<TypedExpr>) return l.map(toExpr);
		return mk(switch e.expr {
			case TConst(TInt(i)): EConst(CInt(Std.string(i)));
			case TConst(TFloat(s)): EConst(CFloat(s));
			case TConst(TString(s)): EConst(CString(s, DoubleQuotes));
			case TConst(TBool(b)): EConst(CIdent(b ? "true" : "false"));
			case TConst(TNull): EConst(CIdent("null"));
			case TConst(TThis): EConst(CIdent("this"));
			case TConst(TSuper): EConst(CIdent("super"));
			case TLocal(v): EConst(CIdent(v.name));
			case TIdent(s): EConst(CIdent(s));
			case TArray(a, b): EArray(toExpr(a), toExpr(b));
			case TBinop(op, a, b): EBinop(op, toExpr(a), toExpr(b));
			case TField(a, fa):
				EField(toExpr(a), switch fa {
					case FInstance(_, _, cf) | FStatic(_, cf) | FAnon(cf) | FClosure(_, cf): cf.get().name;
					case FDynamic(s): s;
					case FEnum(_, ef): ef.name;
				}, Normal);
			case TTypeExpr(m): pathExpr(basePath(m), e.pos).expr;
			case TParenthesis(a): EParenthesis(toExpr(a));
			case TObjectDecl(l): EObjectDecl([for (x in l) (cast {field: x.name, name_pos: x.expr.pos, quotes: Unquoted, expr: toExpr(x.expr)} : ObjectField)]);
			case TArrayDecl(l): EArrayDecl(all(l));
			case TCall(a, l): ECall(toExpr(a), all(l));
			case TNew(c, ps, l):
				switch hint(TInst(c, ps)) {
					case TPath(p): ENew(p, all(l));
					case _: throw "Invalid expression";
				}
			case TUnop(op, post, a): EUnop(op, post, toExpr(a));
			case TFunction(fn): EFunction(FAnonymous, {
					args: [for (a in fn.args) (cast {name: a.v.name, name_pos: e.pos, opt: false, type: hint(a.v.t), value: opt(a.value), meta: metadata(a.v)} : FunctionArg)],
					params: [],
					ret: hint(fn.t),
					expr: toExpr(fn.expr)
				});
			case TVar(v, a): EVars([{
					name: v.name, namePos: e.pos, type: hint(v.t), expr: opt(a), isFinal: @:privateAccess Context.declaresFinal(e), isStatic: false, meta: metadata(v)
				}]);
			case TBlock(l): EBlock(all(l));
			case TFor(v, a, b): EFor(mk(EBinop(OpIn, mk(EConst(CIdent(v.name))), toExpr(a))), toExpr(b));
			case TIf(a, b, c): EIf(toExpr(a), toExpr(b), opt(c));
			case TWhile(a, b, n): EWhile(toExpr(a), toExpr(b), n);
			case TSwitch(a, cl, d): ESwitch(toExpr(a), [for (c in cl) {values: all(c.values), guard: null, expr: toExpr(c.expr)}], opt(d));
			case TTry(a, cl): ETry(toExpr(a), [for (c in cl) (cast {name: c.v.name, name_pos: c.expr.pos, type: hint(c.v.t), expr: toExpr(c.expr)} : Catch)]);
			case TReturn(a): EReturn(opt(a));
			case TBreak: EBreak;
			case TContinue: EContinue;
			case TThrow(a): EThrow(toExpr(a));
			case TCast(a, null): ECast(toExpr(a), null);
			case TCast(a, m):
				var b = basePath(m);
				ECast(toExpr(a), modulePath(b));
			case TMeta(m, a): EMeta(m, toExpr(a));
			case TEnumParameter(_, _, _) | TEnumIndex(_):
				var raw = Context.storeTypedExpr(e);
				raw.expr;
		});
	}
	#end
}

#if macro
/* Text of a typed tree: close to source, or one node a line. */
private class TypedText {
	static var printer = new Printer();

	static function op(o:Binop) return printer.printBinop(o);
	static function type(t:Type) return TypeTools.toString(t);
	static function path(p:Array<String>, name:String) return p.concat([name]).join(".");
	static function module(m:ModuleType)
		return switch m {
			case TClassDecl(_.get() => c): path(c.pack, c.name);
			case TEnumDecl(_.get() => c): path(c.pack, c.name);
			case TTypeDecl(_.get() => c): path(c.pack, c.name);
			case TAbstract(_.get() => c): path(c.pack, c.name);
		}
	static function constant(c:TConstant)
		return switch c {
			case TInt(i): Std.string(i);
			case TFloat(s): s;
			case TString(s): printer.printString(s);
			case TBool(b): b ? "true" : "false";
			case TNull: "null";
			case TThis: "this";
			case TSuper: "super";
		}
	static function fieldName(f:FieldAccess)
		return switch f {
			case FInstance(_, _, _.get() => c) | FStatic(_, _.get() => c) | FAnon(_.get() => c) | FClosure(_, _.get() => c): c.name;
			case FDynamic(s): s;
			case FEnum(_, c): c.name;
		}
	static function meta(m:MetadataEntry)
		return m.name + (m.params == null || m.params.length == 0 ? "" : "(" + printer.printExprs(m.params, ", ") + ")");

	/* top: functions written without the keyword */
	public static function source(e:TypedExpr, tabs:String, top = false):String {
		inline function go(x:TypedExpr) return source(x, tabs);
		inline function list(l:Array<TypedExpr>) return l.map(x -> source(x, tabs)).join(", ");
		var inner = tabs + "\t";
		return switch e.expr {
			case TConst(c): constant(c);
			case TLocal(v): v.name;
			case TIdent(s): s;
			case TArray(a, b): go(a) + "[" + go(b) + "]";
			case TBinop(o, a, b): go(a) + " " + op(o) + " " + go(b);
			case TField(a, f): go(a) + "." + fieldName(f);
			case TTypeExpr(m): module(m);
			case TParenthesis(a): "(" + go(a) + ")";
			case TObjectDecl(l): "{" + [for (f in l) f.name + " : " + go(f.expr)].join(", ") + "}";
			case TArrayDecl(l): "[" + list(l) + "]";
			case TCall(a, l): go(a) + "(" + list(l) + ")";
			case TNew(_.get() => c, _, l): "new " + path(c.pack, c.name) + "(" + list(l) + ")";
			case TUnop(o, false, a): printer.printUnop(o) + " " + go(a);
			case TUnop(o, true, a): go(a) + " " + printer.printUnop(o);
			case TFunction(f):
				(top ? "" : "function") + "(" + [for (a in f.args) a.v.name + ":" + type(a.v.t) + (a.value == null ? "" : " = " + go(a.value))].join(", ") + ") " + go(f.expr);
			case TVar(v, a): "var " + v.name + (a == null ? "" : " = " + go(a));
			case TBlock([]): "{}";
			case TBlock(l): "{\n" + [for (x in l) inner + source(x, inner, top) + ";\n"].join("") + tabs + "}";
			case TFor(v, a, b): "for (" + v.name + " in " + go(a) + ") " + go(b);
			case TIf(a, b, c): "if (" + go(a) + ") " + go(b) + (c == null ? "" : " else " + go(c));
			case TWhile(a, b, true): "while (" + go(a) + ") " + go(b);
			case TWhile(a, b, false): "do (" + go(b) + ") while(" + go(a) + ")";
			case TSwitch(a, cases, d):
				var s = "switch (" + go(a) + ") {\n";
				for (c in cases) s += inner + "case " + list(c.values) + ": " + source(c.expr, inner, top) + ";\n";
				if (d != null) s += inner + "default: " + source(d, inner, top) + "\n";
				s + tabs + "}";
			case TTry(a, l): "try " + go(a) + [for (c in l) " catch (" + c.v.name + ":" + type(c.v.t) + ") " + go(c.expr)].join(", ");
			case TReturn(a): a == null ? "return" : "return " + go(a);
			case TBreak: "break";
			case TContinue: "continue";
			case TThrow(a): "throw " + go(a);
			case TCast(a, null): "cast " + go(a);
			case TCast(a, m): "cast (" + go(a) + "," + module(m) + ")";
			case TMeta(m, a): "@" + meta(m) + " " + go(a);
			case TEnumParameter(a, _, i): go(a) + "[" + i + "]";
			case TEnumIndex(a): "enumIndex " + go(a);
		}
	}

	static function parts(tabs:String, l:Array<String>)
		return l.length == 0 ? "" : l.length == 1 && l[0].indexOf("\n") < 0 ? " " + l[0] : [for (s in l) "\n" + tabs + "\t" + s].join("");
	static function local(v:TVar, ?t:Type) return "[Local " + v.name + "(" + v.id + "):" + type(v.t) + (t == null ? "" : ":" + type(t)) + "]";

	public static function tree(e:TypedExpr, tabs:String):String {
		var inner = tabs + "\t", deep = inner + "\t";
		function node(name:String, l:Array<String>) return "[" + name + ":" + type(e.t) + "]" + parts(tabs, l);
		function sub(name:String, t:Type, l:Array<String>) return "[" + name + ":" + type(t) + "]" + parts(inner, l);
		inline function go(x:TypedExpr) return tree(x, inner);
		inline function all(l:Array<TypedExpr>) return l.map(x -> tree(x, inner));
		inline function member(c:ClassField) return c.name + ":" + type(c.type);
		return switch e.expr {
			case TConst(c): node("Const", [constant(c)]);
			case TLocal(v): local(v, e.t);
			case TIdent(s): node("Ident", [s]);
			case TArray(a, b): node("Array", [go(a), go(b)]);
			case TBinop(o, a, b): node("Binop", [go(a), op(o), go(b)]);
			case TUnop(o, post, a): node("Unop", [printer.printUnop(o), post ? "Postfix" : "Prefix", go(a)]);
			case TField(a, f):
				node("Field", [go(a), switch f {
					case FInstance(c, p, _.get() => q): sub("FInstance", e.t, [type(TInst(c, p)), member(q)]);
					case FStatic(_.get() => c, _.get() => q): sub("FStatic", e.t, [path(c.pack, c.name), member(q)]);
					case FClosure(c, _.get() => q): sub("FClosure", e.t, [c == null ? "None" : type(TInst(c.c, c.params)), member(q)]);
					case FAnon(_.get() => q): sub("FAnon", e.t, [member(q)]);
					case FDynamic(s): sub("FDynamic", e.t, [s]);
					case FEnum(_.get() => n, q): sub("FEnum", e.t, [path(n.pack, n.name), q.name]);
				}]);
			case TTypeExpr(m): "[TypeExpr " + module(m) + ":" + type(e.t) + "]";
			case TParenthesis(a): node("Parenthesis", [go(a)]);
			case TObjectDecl(l): node("ObjectDecl", [for (f in l) f.name + ": " + go(f.expr)]);
			case TArrayDecl(l): node("ArrayDecl", all(l));
			case TCall(a, l): node("Call", [go(a)].concat(all(l)));
			case TNew(c, p, l): node("New", [type(TInst(c, p))].concat(all(l)));
			case TFunction(f):
				node("Function", [for (a in f.args) sub("Arg", a.v.t, a.value == null ? [local(a.v)] : [local(a.v), go(a.value)])].concat([go(f.expr)]));
			case TVar(v, a): "[Var " + v.name + "(" + v.id + "):" + type(v.t) + "]" + parts(tabs, a == null ? [] : [go(a)]);
			case TBlock(l): node("Block", all(l));
			case TFor(v, a, b): node("For", [local(v), go(a), go(b)]);
			case TIf(a, b, c):
				var l = [go(a), "[Then:" + type(b.t) + "] " + go(b)];
				if (c != null) l.push("[Else:" + type(c.t) + "] " + go(c));
				node("If", l);
			case TWhile(a, b, first): node(first ? "While" : "Do", [go(a), go(b)]);
			case TSwitch(a, cases, d):
				var l = [go(a)];
				for (c in cases) l.push(sub("Case", c.expr.t, all(c.values).concat([tree(c.expr, deep)])));
				if (d != null) l.push(sub("Default", d.t, [tree(d, deep)]));
				node("Switch", l);
			case TTry(a, l): node("Try", [go(a)].concat([for (c in l) "Catch " + local(c.v) + parts(inner, [tree(c.expr, deep)])]));
			case TReturn(a): node("Return", a == null ? [] : [go(a)]);
			case TBreak: node("Break", []);
			case TContinue: node("Continue", []);
			case TThrow(a): node("Throw", [go(a)]);
			case TCast(a, m): node("Cast", m == null ? [go(a)] : [go(a), "[TypeExpr " + module(m) + ":" + type(e.t) + "]"]);
			case TMeta(m, a): node("Meta", [meta(m), go(a)]);
			case TEnumParameter(a, f, i): node("EnumParameter", [go(a), f.name, "" + i]);
			case TEnumIndex(a): node("EnumIndex", [go(a)]);
		}
	}
}
#end
