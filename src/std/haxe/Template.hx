package haxe;

private enum Node {
	Text(s:String);
	Value(e:Void->Dynamic);
	Branch(c:Void->Dynamic, yes:Node, no:Null<Node>);
	Each(e:Void->Dynamic, body:Node);
	Seq(l:Array<Node>);
	Macro(name:String, args:Array<Node>);
}

private typedef Part = {p:String, s:Bool};
private typedef Piece = {s:String, tag:Bool, args:Null<Array<String>>};

class Template {
	public static var globals:Dynamic = {};

	static final marker = ~/::([A-Za-z0-9_ ()&|!+=\/><*."-]+)::|\$\$([A-Za-z0-9_-]+)\(/;
	static final sign = ~/\(|\)|[ \r\n\t]*"[^"]*"[ \r\n\t]*|[!+=\/><*.&|-]+/;
	static final word = ~/^[ ]*([^ ]+)[ ]*$/;
	static final integer = ~/^[0-9]+$/;
	static final float = ~/^([+-]?)(?=\d|,\d)\d*(,\d*)?([Ee]([+-]?\d+))?$/;

	final root:Node;
	var context:Dynamic;
	var macros:Dynamic;
	var stack:List<Dynamic>;
	var buf:StringBuf;
	/* parser state */
	var pieces:Array<Piece>;
	var at:Int;

	public function new(str:String) {
		root = parse(str);
	}

	function parse(str:String):Node {
		var outerPieces = pieces, outerAt = at;
		pieces = cut(str);
		at = 0;
		var r = sequence();
		if (at < pieces.length) throw "Unexpected '" + !pieces[at].tag + "'";
		pieces = outerPieces;
		at = outerAt;
		return r;
	}

	public function execute(context:Dynamic, ?macros:Dynamic):String {
		this.macros = macros == null ? {} : macros;
		this.context = context;
		stack = new List();
		buf = new StringBuf();
		run(root);
		return buf.toString();
	}

	function resolve(v:String):Dynamic {
		if (v == "__current__") return context;
		for (i => o in [context].concat(Lambda.array(stack))) {
			if (i == 0 && !Reflect.isObject(o)) continue;
			var r = Reflect.getProperty(o, v);
			if (r != null || Reflect.hasField(o, v)) return r;
		}
		return Reflect.field(globals, v);
	}

	/* ---- text ---- */

	static function cut(s:String):Array<Piece> {
		var r:Array<Piece> = [];
		while (marker.match(s)) {
			var m = marker.matchedPos();
			if (m.pos > 0) r.push({s: s.substr(0, m.pos), tag: false, args: null});
			if (marker.matched(1) != null) {
				r.push({s: marker.matched(1), tag: true, args: null});
				s = marker.matchedRight();
				continue;
			}
			var name = marker.matched(2), i = m.pos + m.len, from = i, depth = 1, args = [];
			while (true) {
				if (i >= s.length) throw "Unclosed macro parenthesis";
				switch s.charAt(i) {
					case "(": depth++;
					case ")":
						if (--depth == 0) break;
					case "," if (depth == 1):
						args.push(s.substring(from, i));
						from = i + 1;
				}
				i++;
			}
			args.push(s.substring(from, i));
			r.push({s: name, tag: true, args: args});
			s = s.substr(i + 1);
		}
		if (s.length > 0) r.push({s: s, tag: false, args: null});
		return r;
	}

	function sequence():Node {
		var l = [];
		while (at < pieces.length) {
			var p = pieces[at];
			if (p.tag && p.args == null && (p.s == "end" || p.s == "else" || StringTools.startsWith(p.s, "elseif "))) break;
			at++;
			l.push(piece(p));
		}
		return l.length == 1 ? l[0] : Seq(l);
	}

	function piece(p:Piece):Node {
		if (!p.tag) return Text(p.s);
		if (p.args != null) return Macro(p.s, [for (a in p.args) parse(a)]);
		function opens(word:String) return StringTools.startsWith(p.s, word);       /* whatever follows */
		if (opens("if")) return branch(p.s.substr(2));
		if (opens("foreach")) {
			var e = expression(p.s.substr(7)), body = sequence();
			if (at >= pieces.length || pieces[at++].s != "end") throw "Unclosed 'foreach'";
			return Each(e, body);
		}
		if (sign.match(p.s)) return Value(expression(p.s));
		var name = p.s;
		return Value(() -> resolve(name));
	}

	function branch(cond:String):Node {
		var c = expression(cond), yes = sequence();
		if (at >= pieces.length) throw "Unclosed 'if'";
		var p = pieces[at++];
		if (p.s == "end") return Branch(c, yes, null);
		if (p.s != "else") return Branch(c, yes, branch(p.s.substr(6)));
		var no = sequence();
		if (at >= pieces.length || pieces[at++].s != "end") throw "Unclosed 'else'";
		return Branch(c, yes, no);
	}

	/* ---- expressions ---- */

	/* A name or text is a word, everything else a sign. Spaces stay with the words. */
	static function lex(s:String):Array<Part> {
		var l:Array<Part> = [];
		while (sign.match(s)) {
			var left = sign.matchedLeft(), t = sign.matched(0);
			if (left != "") l.push({p: left, s: true});
			l.push({p: t, s: t.indexOf('"') >= 0});
			s = sign.matchedRight();
		}
		var i = 0;
		while (i < s.length && s.charAt(i) == " ") i++;
		if (i < s.length) l.push({p: s.substr(i), s: true});
		return l;
	}
	static function skip(l:Array<Part>) while (l.length > 0 && blank(l[0].p)) l.shift();
	static function blank(s:String):Bool {
		for (i in 0...s.length) if (s.charAt(i) != " ") return false;
		return true;
	}
	/* A word may not have spaces inside. */
	static function bare(s:String):String {
		word.match(s);
		return word.matched(1);
	}

	function expression(src:String):Void->Dynamic {
		var l = lex(src), e;
		try {
			e = operand(l);
			if (l.length > 0) throw l[0].p;
		} catch (s:String) throw "Unexpected '" + s + "' in " + (StringTools.startsWith(src, " ") ? src.substr(1) : src);
		return function():Dynamic {
			try return e() catch (exc:Dynamic) throw "Error : " + Std.string(exc) + " in " + src;
		}
	}

	function operand(l:Array<Part>):Void->Dynamic {
		var e = atom(l);
		while (l.length > 0 && l[0].p == ".") {
			l.shift();
			var part = l.shift();
			if (part == null || !part.s) throw part.p;
			var f = bare(part.p), host = e;
			e = () -> Reflect.field(host(), f);
		}
		return e;
	}

	function constant(t:String):Void->Dynamic {
		t = bare(t);
		if (t.charAt(0) == '"') {
			var s = t.substr(1, t.length - 2);
			return () -> s;
		}
		if (integer.match(t)) {
			var i = Std.parseInt(t);
			return () -> i;
		}
		if (float.match(t)) {
			var f = Std.parseFloat(t);
			return () -> f;
		}
		return () -> resolve(t);
	}

	/* A misplaced part inside parentheses is thrown as it is. */
	function atom(l:Array<Part>):Void->Dynamic {
		skip(l);
		var t = l.shift();
		skip(l);
		if (t == null) throw "<eof>";
		if (t.s) return constant(t.p);
		switch t.p {
			case "(":
				var a = operand(l);
				skip(l);
				var op = l.shift();
				if (op == null || op.s) throw op;
				if (op.p == ")") return a;
				var b = operand(l);
				skip(l);
				var close = l.shift();
				skip(l);
				if (close == null || close.p != ")") throw close;
				return binary(op.p, a, b);
			case "!":
				var a = operand(l);
				return function():Dynamic {
					var v:Dynamic = a();
					return v == null || v == false;
				}
			case "-":
				var a = operand(l);
				return () -> -a();
		}
		throw t.p;
	}

	static function binary(op:String, a:Void->Dynamic, b:Void->Dynamic):Void->Dynamic
		return switch op {
			case "+": () -> a() + b();
			case "-": () -> a() - b();
			case "*": () -> a() * b();
			case "/": () -> a() / b();
			case ">": () -> a() > b();
			case "<": () -> a() < b();
			case ">=": () -> a() >= b();
			case "<=": () -> a() <= b();
			case "==": () -> a() == b();
			case "!=": () -> a() != b();
			case "&&": () -> a() && b();
			case "||": () -> a() || b();
			case _: throw "Unknown operation " + op;
		}

	/* ---- output ---- */

	function run(n:Node) {
		switch n {
			case Text(s): buf.add(s);
			case Value(e): buf.add(Std.string(e()));
			case Seq(l): for (x in l) run(x);
			case Branch(c, yes, no):
				var v:Dynamic = c();
				if (v == null || v == false) {
					if (no != null) run(no);
				} else run(yes);
			case Each(e, body):
				var v:Dynamic = e(), it:Iterator<Dynamic>;
				try {
					var x:Dynamic = v.iterator();
					if (x.hasNext == null) throw null;
					it = x;
				} catch (_:Dynamic) {
					try {
						if (v.hasNext == null) throw null;
						it = v;
					} catch (_:Dynamic) throw "Cannot iter on " + v;
				}
				stack.push(context);
				for (x in it) {
					context = x;
					run(body);
				}
				context = stack.pop();
			case Macro(name, args):
				var f:Dynamic = Reflect.field(macros, name), values:Array<Dynamic> = [resolve], keep = buf;
				for (a in args)
					switch a {
						case Value(e): values.push(e());
						case _:
							buf = new StringBuf();
							run(a);
							values.push(buf.toString());
					}
				buf = keep;
				try buf.add(Std.string(Reflect.callMethod(macros, f, values))) catch (e:Dynamic) {
					var shown = try values.join(",") catch (_:Dynamic) "???";
					throw 'Macro call $name($shown) failed (' + Std.string(e) + ")";
				}
		}
	}
}
