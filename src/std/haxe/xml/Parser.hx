package haxe.xml;

class XmlParserException {
	public var message:String;
	public var lineNumber:Int;
	public var positionAtLine:Int;
	public var position:Int;
	public var xml:String;

	public function new(message:String, xml:String, position:Int) {
		this.message = message;
		this.xml = xml;
		this.position = position;
		lineNumber = 1;
		positionAtLine = 0;
		for (i in 0...position)
			switch StringTools.fastCodeAt(xml, i) {
				case "\n".code:
					lineNumber++;
					positionAtLine = 0;
				case "\r".code:
				case _: positionAtLine++;
			}
	}
	public function toString():String {
		var name = Type.getClassName(Type.getClass(this));
		return '$name: $message at line $lineNumber char $positionAtLine';
	}
}

/* Recursive descent over the text, one level per open element. */
class Parser {
	static final entities = ["lt" => "<", "gt" => ">", "amp" => "&", "quot" => '"', "apos" => "'"];

	final s:String;
	final strict:Bool;
	var p = 0;
	/* the text ended inside an entity, which closes everything */
	var loose = false;
	/* where the last entity of a text ended */
	var after = -1;

	static public function parse(str:String, strict = false) {
		var doc = Xml.createDocument();
		new Parser(str, strict).content(doc);
		return doc;
	}

	function new(s, strict) {
		this.s = s;
		this.strict = strict;
	}

	inline function at(i:Int):Int return StringTools.fastCodeAt(s, i);
	function fail(msg:String, ?pos:Int):Dynamic throw new XmlParserException(msg, s, pos == null ? p : pos);
	function need() if (p >= s.length) fail("Unexpected end");

	static inline function space(c:Int) return c == " ".code || c == "\n".code || c == "\t".code || c == "\r".code;
	static inline function nameChar(c:Int)
		return (c >= "a".code && c <= "z".code) || (c >= "A".code && c <= "Z".code) || (c >= "0".code && c <= "9".code)
			|| c == ":".code || c == ".".code || c == "_".code || c == "-".code;

	function skip() while (p < s.length && space(at(p))) p++;

	function name() {
		var from = p;
		while (p < s.length && nameChar(at(p))) p++;
		var r = s.substring(from, p);
		return r;
	}

	function until(mark:String) {
		var e = s.indexOf(mark, p);
		if (e < 0) fail("Unexpected end", s.length);
		var r = s.substring(p, e);
		p = e + mark.length;
		return r;
	}

	function content(parent:Xml) {
		var element = parent.nodeType == Xml.Element, tail = false;
		while (true) {
			if (p >= s.length) {
				if (element && !loose) fail(tail ? 'Unclosed node <${parent.nodeName}>' : "Unexpected end", s.length);
				return;
			}
			tail = true;
			if (at(p) != "<".code) {
				var t = text("<".code);
				if (!element && p >= s.length && after == p && !loose && parent.firstChild() != null) return;
				parent.addChild(Xml.createPCData(t));
				continue;
			}
			p++;
			skip();
			need();
			switch at(p) {
				case "!".code: markup(parent);
				case "?".code:
					p++;
					var body = until("?>");
					parent.addChild(Xml.createProcessingInstruction(body));
				case "/".code:
					var from = ++p;
					skip();
					need();
					name();
					var n = s.substring(from, p);       /* spaces before the name count */
					if (n.length == 0) fail("Expected node name");
					need();
					if (!element) fail('Unexpected </$n>, tag is not open');
					if (n != parent.nodeName) fail('Expected </${parent.nodeName}>');
					skip();
					need();
					if (at(p) != ">".code) fail("Expected >");
					p++;
					return;
				case _:
					var n = name();
					if (n.length == 0) fail("Expected node name");
					var x = Xml.createElement(n);
					parent.addChild(x);
					if (attributes(x)) {
						x.addChild(Xml.createPCData(""));
						content(x);
						var kids = [for (c in x) c];
						if (kids.length > 1) x.removeChild(kids[0]);
					}
			}
		}
	}

	function markup(parent:Xml) {
		var c = at(p + 1);
		if (c == "[".code) {
			if (s.substr(p + 2, 6).toUpperCase() != "CDATA[") fail("Expected <![CDATA[", p + 2);
			p += 8;
			parent.addChild(Xml.createCData(until("]]>")));
		} else if (c == "D".code || c == "d".code) {
			if (s.substr(p + 2, 6).toUpperCase() != "OCTYPE") fail("Expected <!DOCTYPE");
			p += 8;
			var from = ++p, depth = 0;
			while (true) {
				need();
				var c = at(p);
				if (c == "[".code) depth++; else if (c == "]".code) depth--; else if (c == ">".code && depth == 0) break;
				p++;
			}
			parent.addChild(Xml.createDocType(s.substring(from, p)));
			p++;
		} else if (c != "-".code || at(p + 2) != "-".code) {
			fail("Expected <!--");
		} else {
			p += 3;
			parent.addChild(Xml.createComment(until("-->")));
		}
	}

	/* Reads up to the end of the opening tag; true when the element has content. */
	function attributes(x:Xml):Bool {
		while (true) {
			skip();
			need();
			switch at(p) {
				case "/".code:
					p++;
					need();
					if (at(p) != ">".code) fail("Expected >");
					p++;
					return false;
				case ">".code:
					p++;
					return true;
				case _:
			}
			var n = name();
			if (n.length == 0) fail("Expected attribute name");
			need();
			if (x.exists(n)) fail('Duplicate attribute [$n]');
			skip();
			need();
			if (at(p) != "=".code) fail("Expected =");
			p++;
			skip();
			need();
			var q = at(p);
			if (q != '"'.code && q != "'".code) fail('Expected "');
			p++;
			var v = text(q);
			need();
			p++;
			x.set(n, v);
		}
	}

	/* Character data with entities, stopping before the given character. */
	function text(stop:Int):String {
		var b = new StringBuf(), attr = stop != "<".code;
		while (p < s.length) {
			var c = at(p);
			if (c == stop) break;
			if (attr && strict && (c == "<".code || c == ">".code)) fail("Invalid unescaped " + String.fromCharCode(c) + " in attribute value");
			if (c == "&".code) {
				entity(b, stop);
				continue;
			}
			b.addChar(c);
			p++;
		}
		return b.toString();
	}

	function entity(b:StringBuf, stop:Int) {
		var from = p + 1, e = from;
		while (e < s.length && (nameChar(at(e)) || at(e) == "#".code)) e++;
		if (e >= s.length || at(e) != ";".code) {
			if (strict) {
				p = e;
				if (e >= s.length) fail("Unexpected end");
				fail("Invalid character in entity: " + String.fromCharCode(at(e)));
			}
			b.add("&" + s.substring(from, e));
			p = e;
			if (p >= s.length) loose = true;
			return;
		}
		var n = s.substring(from, e);
		if (n.charAt(0) == "#") {
			var code = n.charAt(1) == "x" ? Std.parseInt("0" + n.substr(1)) : Std.parseInt(n.substr(1));
			b.addChar(code);
		} else if (entities.exists(n)) b.add(entities[n]);
		else {
			if (strict) {
				p = e;
				fail("Undefined entity: " + n);
			}
			b.add("&" + n + ";");
		}
		after = p = e + 1;
	}
}
