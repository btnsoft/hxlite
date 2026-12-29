package haxe.macro;

import haxe.macro.Expr;

/* Turns syntax trees back into source text. */
class Printer {
	var tabs = "";
	var tab:String;

	public function new(tabString:String = "\t") tab = tabString;

	public function printUnop(op:Unop):String
		return switch op {
			case OpIncrement: "++";
			case OpDecrement: "--";
			case OpNot: "!";
			case OpNeg: "-";
			case OpNegBits: "~";
			case OpSpread: "...";
		}

	public function printBinop(op:Binop):String
		return switch op {
			case OpAdd: "+";
			case OpMult: "*";
			case OpDiv: "/";
			case OpSub: "-";
			case OpAssign: "=";
			case OpEq: "==";
			case OpNotEq: "!=";
			case OpGt: ">";
			case OpGte: ">=";
			case OpLt: "<";
			case OpLte: "<=";
			case OpAnd: "&";
			case OpOr: "|";
			case OpXor: "^";
			case OpBoolAnd: "&&";
			case OpBoolOr: "||";
			case OpShl: "<<";
			case OpShr: ">>";
			case OpUShr: ">>>";
			case OpMod: "%";
			case OpInterval: "...";
			case OpArrow: "=>";
			case OpIn: "in";
			case OpNullCoal: "??";
			case OpAssignOp(o): printBinop(o) + "=";
		}

	function escape(s:String, q:String):String {
		var b = new StringBuf();
		b.add(q);
		for (i in 0...s.length)
			switch s.charAt(i) {
				case "\n": b.add("\\n");
				case "\t": b.add("\\t");
				case "\r": b.add("\\r");
				case "\\": b.add("\\\\");
				case '"': b.add('\\"');
				case "'": b.add("\\'");
				case c: b.add(c);
			}
		b.add(q);
		return b.toString();
	}

	public function printString(s:String):String return escape(s, '"');
	public function printFormatString(s:String):String return escape(s, "'");

	public function printConstant(c:Constant):String
		return switch c {
			case CString(s, null): printString(s);
			case CString(s, SingleQuotes): printFormatString(s);
			case CString(s, _): printString(s);
			case CIdent(s): s;
			case CInt(s, x) | CFloat(s, x): x == null ? s : s + x;
			case CRegexp(s, o): '~/$s/$o';
		}

	public function printTypeParam(p:TypeParam):String
		return switch p {
			case TPType(t): printComplexType(t);
			case TPExpr(e): printExpr(e);
		}

	public function printTypePath(p:TypePath):String {
		var s = p.pack.concat([p.name]).join(".");
		if (p.sub != null) s += "." + p.sub;
		if (p.params != null && p.params.length > 0) s += "<" + p.params.map(printTypeParam).join(", ") + ">";
		return s;
	}

	public function printComplexType(t:ComplexType):String
		return switch t {
			case TPath(p): printTypePath(p);
			case TFunction([a], r):
				var l = printComplexType(a);
				(switch a {
					case TFunction(_, _): '($l)';
					case TNamed(_, _): '($l)';
					case TOptional(TNamed(_, _)): '($l)';
					case _: l;
				}) + " -> " + result(r);
			case TFunction(args, r): "(" + args.map(printComplexType).join(", ") + ") -> " + result(r);
			case TAnonymous(fields): "{ " + [for (f in fields) printField(f) + "; "].join("") + "}";
			case TParent(t): "(" + printComplexType(t) + ")";
			case TOptional(t): "?" + printComplexType(t);
			case TNamed(n, t): n + ":" + printComplexType(t);
			case TExtend(ps, fields): "{" + [for (p in ps) "> " + printTypePath(p) + ", "].join("") + [for (f in fields) printField(f) + "; "].join("") + "}";
			case TIntersection(l): l.map(printComplexType).join(" & ");
		}

	function result(t:ComplexType):String
		return t.match(TFunction(_, _)) ? "(" + printComplexType(t) + ")" : printComplexType(t);

	public function printMetadata(m:MetadataEntry):String
		return "@" + m.name + (m.params != null && m.params.length > 0 ? "(" + printExprs(m.params, ", ") + ")" : "");

	public function printAccess(a:Access):String
		return switch a {
			case AStatic: "static";
			case APublic: "public";
			case APrivate: "private";
			case AOverride: "override";
			case AInline: "inline";
			case ADynamic: "dynamic";
			case AMacro: "macro";
			case AFinal: "final";
			case AExtern: "extern";
			case AAbstract: "abstract";
			case AOverload: "overload";
		}

	function hint(t:Null<ComplexType>, sep = ":"):String return t == null ? "" : sep + printComplexType(t);
	function init(e:Null<Expr>):String return e == null ? "" : " = " + printExpr(e);
	function metas(l:Null<Metadata>, sep:String):String return l == null ? "" : [for (m in l) printMetadata(m) + sep].join("");
	function typeParams(l:Null<Array<TypeParamDecl>>):String
		return l == null || l.length == 0 ? "" : "<" + l.map(printTypeParamDecl).join(", ") + ">";
	function docText(d:Null<String>):String return d == null || d == "" ? "" : '/**\n$tabs$tab${StringTools.replace(d, "\n", "\n" + tabs + tab)}\n$tabs**/\n$tabs';

	public function printField(f:Field):String {
		var access = f.access == null ? [] : f.access, isVar = !f.kind.match(FFun(_)), final_ = isVar && access.contains(AFinal);
		return docText(f.doc) + metas(f.meta, '\n$tabs') + [for (a in access) if (!(final_ && a == AFinal)) printAccess(a) + " "].join("")
			+ switch f.kind {
				case FVar(t, e): (final_ ? "final " : "var ") + f.name + hint(t, " : ") + init(e);
				case FProp(g, st, t, e): (final_ ? "final " : "var ") + '${f.name}($g, $st)' + hint(t, " : ") + init(e);
				case FFun(fn): "function " + f.name + printFunction(fn);
			}
	}

	public function printTypeParamDecl(p:TypeParamDecl):String
		return metas(p.meta, " ") + p.name + (p.params != null && p.params.length > 0 ? "<" + p.params.map(printTypeParamDecl).join(", ") + ">" : "")
			+ (p.constraints != null && p.constraints.length > 0 ? ":(" + p.constraints.map(printComplexType).join(", ") + ")" : "")
			+ (p.defaultType != null ? "=" + printComplexType(p.defaultType) : "");

	public function printFunctionArg(a:FunctionArg):String
		return (a.opt ? "?" : "") + a.name + hint(a.type) + init(a.value);

	public function printFunction(f:Function, ?kind:FunctionKind):String {
		var bare = kind == FArrow && f.args.length == 1 && f.args[0].type == null && f.args[0].opt != true && f.args[0].value == null
			&& (f.args[0].meta == null || f.args[0].meta.length == 0);
		var args = f.args.map(printFunctionArg).join(", ");
		return typeParams(f.params) + (bare ? args : "(" + args + ")") + hint(f.ret) + (kind == FArrow ? " ->" : "") + (f.expr == null ? "" : " " + printExpr(f.expr));
	}

	public function printVar(v:Var):String return metas(v.meta, " ") + v.name + hint(v.type) + init(v.expr);

	/* Runs f one level deeper. */
	function indented(f:Void->String):String {
		var old = tabs;
		tabs += tab;
		var s = f();
		tabs = old;
		return s;
	}

	function printStructure(fields:Array<Field>):String
		return "{\n" + indented(() -> [for (f in fields) tabs + printField(f) + ";\n"].join("")) + tabs + "}";

	static function ending(k:FieldType):String
		return switch k {
			case FFun(f) if (f.expr != null && f.expr.expr.match(EBlock(_))): "";
			case _: ";";
		}

	function printBody(fields:Array<Field>):String
		return "{\n" + indented(() -> [for (f in fields) tabs + printField(f) + ending(f.kind)].join("\n")) + "\n}";

	public function printTypeDefinition(t:TypeDefinition, printPackage = true):String {
		if (t == null) return "#NULL";
		var old = tabs;
		tabs = "";
		var s = printPackage && t.pack != null && t.pack.length > 0 ? "package " + t.pack.join(".") + ";\n" : "";
		s += docText(t.doc) + metas(t.meta, " ") + (t.isExtern ? "extern " : "");
		var name = t.name + typeParams(t.params);
		s += switch t.kind {
			case TDEnum:
				"enum " + name + " {\n" + indented(() -> [for (f in t.fields)
					tabs + docText(f.doc) + metas(f.meta, " ") + f.name + (switch f.kind {
						case FFun(fn): printFunction(fn);
						case FVar(t, _) | FProp(_, _, t, _): hint(t);
					}) + ";"].join("\n")) + "\n}";
			case TDStructure: "typedef " + name + " = " + printStructure(t.fields);
			case TDClass(sup, ifs, isInterface, isFinal, isAbstract):
				(isFinal ? "final " : "") + (isAbstract ? "abstract " : "") + (isInterface ? "interface " : "class ") + name
					+ (sup != null ? " extends " + printTypePath(sup) : "")
					+ (ifs != null ? [for (i in ifs) (isInterface ? " extends " : " implements ") + printTypePath(i)].join("") : "") + " " + printBody(t.fields);
			case TDAlias(TAnonymous([])): "typedef " + name + " = { };";
			case TDAlias(TAnonymous(fields)): "typedef " + name + " = " + printStructure(fields) + ";";
			case TDAlias(TExtend(ps, fields)):
				"typedef " + name + " = {\n" + indented(() -> tabs + ">" + ps.map(printTypePath).join(",\n" + tabs + ">") + ",\n"
					+ [for (f in fields) tabs + printField(f) + ";\n"].join("")) + "};";
			case TDAlias(ct): "typedef " + name + " = " + printComplexType(ct) + ";";
			case TDAbstract(under, flags, from, to):
				var fromL = from == null ? [] : from.copy(), toL = to == null ? [] : to.copy(), isEnum = false;
				if (flags != null)
					for (f in flags)
						switch f {
							case AbEnum: isEnum = true;
							case AbFrom(ct): fromL.push(ct);
							case AbTo(ct): toL.push(ct);
						}
				(isEnum ? "enum " : "") + "abstract " + name + (under == null ? "" : "(" + printComplexType(under) + ")")
					+ [for (x in fromL) " from " + printComplexType(x)].join("") + [for (x in toL) " to " + printComplexType(x)].join("") + " " + printBody(t.fields);
			case TDField(kind, access): printField({name: t.name, pos: t.pos, kind: kind, access: access}) + ending(kind);
		}
		tabs = old;
		return s;
	}

	public function printExprs(l:Array<Expr>, sep:String):String return l.map(printExpr).join(sep);

	function caseBody(e:Null<Expr>):String
		return e == null ? "" : switch e.expr {
			case EBlock(_): printExpr(e) + ";";
			case _: printExpr({expr: EBlock([e]), pos: e.pos}) + ";";
		}

	public function printObjectFieldKey(f:ObjectField):String return f.quotes == Quoted ? '"${f.field}"' : f.field;
	public function printObjectField(f:ObjectField):String return printObjectFieldKey(f) + " : " + printExpr(f.expr);

	/* One line for every node: where it is, and by its indentation how deep. */
	public function printExprWithPositions(e:Expr):String {
		var out = new StringBuf();
		function line(e:Expr, depth:Int, text:String) {
			var at = #if macro Context.getPosInfos(e.pos) #else e.pos #end;
			inline function number(n:Int) return StringTools.lpad(Std.string(n), " ", 4);
			out.add(number(at.min) + "-" + number(at.max) + " ");
			for (_ in 0...depth) out.add(tab);
			out.add(text + "\n");
		}
		function node(e:Expr, depth:Int) {
			var name = e.expr.getName();
			inline function here(text:String) line(e, depth, text);
			function below(x:Null<Expr>, by = 1) if (x != null) node(x, depth + by);
			switch e.expr {
				case EConst(c): here(printConstant(c));
				case EObjectDecl(fields):
					here(name);
					for (f in fields) {
						here(f.field);
						below(f.expr);
					}
				case EVars(vars):
					here(name);
					for (v in vars) if (v.expr != null) {
						here(v.name);
						below(v.expr);
					}
				case ESwitch(x, cases, other):
					here(name);
					below(x);
					for (c in cases) {
						for (v in c.values) below(v, 2);
						below(c.expr, 3);
					}
					below(other, 3);
				case ETry(x, catches):
					here(name);
					below(x);
					for (c in catches) below(c.expr, 2);
				case EFunction(_, f):
					here(name);
					below(f.expr);
				case _:
					here(name + switch e.expr {
						case EBinop(op, _, _): " " + printBinop(op);
						case EUnop(op, _, _): " " + printUnop(op);
						case EField(_, field, kind): ' $field (${kind == null ? Normal : kind})';
						case ENew(t, _): " " + printTypePath(t);
						case EMeta(m, _): " " + printMetadata(m);
						case _: "";
					});
					ExprTools.iter(e, x -> below(x));
			}
		}
		node(e, 0);
		return out.toString();
	}

	public function printExpr(e:Expr):String {
		if (e == null) return "#NULL";
		return switch e.expr {
			case EConst(c): printConstant(c);
			case EArray(a, b): '${printExpr(a)}[${printExpr(b)}]';
			case EBinop(op, a, b): '${printExpr(a)} ${printBinop(op)} ${printExpr(b)}';
			case EField(a, n, k): printExpr(a) + (k == Safe ? "?." : ".") + n;
			case EParenthesis(a): '(${printExpr(a)})';
			case EObjectDecl([]): "{ }";
			case EObjectDecl(fl): "{ " + fl.map(f -> printObjectField(f)).join(", ") + " }";
			case EArrayDecl(l): "[" + printExprs(l, ", ") + "]";
			case ECall(a, l): printExpr(a) + "(" + printExprs(l, ", ") + ")";
			case ENew(t, l): "new " + printTypePath(t) + "(" + printExprs(l, ", ") + ")";
			case EUnop(op, true, a): printExpr(a) + printUnop(op);
			case EUnop(op, false, a): printUnop(op) + printExpr(a);
			case EFunction(FNamed(n, inl), f): (inl ? "inline " : "") + "function " + n + printFunction(f);
			case EFunction(FArrow, f): printFunction(f, FArrow);
			case EFunction(_, f): "function" + printFunction(f);
			case EVars([]): "var ";
			case EVars(vl): (vl[0].isStatic ? "static " : "") + (vl[0].isFinal ? "final " : "var ") + vl.map(printVar).join(", ");
			case EBlock([]): "{ }";
			case EBlock(l):
				var old = tabs;
				tabs += tab;
				var s = '{\n$tabs' + printExprs(l, ';\n$tabs');
				tabs = old;
				s + ';\n$tabs}';
			case EFor(a, b): 'for (${printExpr(a)}) ${printExpr(b)}';
			case EIf(c, a, null): 'if (${printExpr(c)}) ${printExpr(a)}';
			case EIf(c, a, b): 'if (${printExpr(c)}) ${printExpr(a)} else ${printExpr(b)}';
			case EWhile(c, a, true): 'while (${printExpr(c)}) ${printExpr(a)}';
			case EWhile(c, a, false): 'do ${printExpr(a)} while (${printExpr(c)})';
			case ESwitch(a, cl, d):
				var old = tabs;
				tabs += tab;
				var s = 'switch ${printExpr(a)} {\n$tabs' + [for (c in cl)
					"case " + printExprs(c.values, ", ") + (c.guard != null ? ' if (${printExpr(c.guard)}):' : ":") + caseBody(c.expr)].join('\n$tabs');
				if (d != null) s += '\n${tabs}default:' + (d.expr == null ? "" : caseBody(d));
				tabs = old;
				s + '\n$tabs}';
			case ETry(a, cl): "try " + printExpr(a) + [for (c in cl) ' catch(${c.name}${hint(c.type)}) ${printExpr(c.expr)}'].join("");
			case EReturn(a): a == null ? "return" : "return " + printExpr(a);
			case EBreak: "break";
			case EContinue: "continue";
			case EUntyped(a): "untyped " + printExpr(a);
			case EThrow(a): "throw " + printExpr(a);
			case ECast(a, t): t == null ? "cast " + printExpr(a) : 'cast(${printExpr(a)}, ${printComplexType(t)})';
			case EIs(a, t): '${printExpr(a)} is ${printComplexType(t)}';
			case EDisplay(a, _): '#DISPLAY(${printExpr(a)})';
			case ETernary(c, a, b): '${printExpr(c)} ? ${printExpr(a)} : ${printExpr(b)}';
			case ECheckType(a, t): '(${printExpr(a)} : ${printComplexType(t)})';
			case EMeta({name: ":implicitReturn"}, {expr: EReturn(a)}): printExpr(a);
			case EMeta(m, a): printMetadata(m) + " " + printExpr(a);
		}
	}
}
