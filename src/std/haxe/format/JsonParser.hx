package haxe.format;

class JsonParser {
	static public inline function parse(str:String):Dynamic return new JsonParser(str).doParse();

	var str:String;
	var pos:Int;

	function new(str:String) {
		this.str = str;
		pos = 0;
	}
	inline function next():Int return StringTools.fastCodeAt(str, pos++);

	function doParse():Dynamic {
		var r = value();
		while (pos < str.length)
			switch next() {
				case " ".code | "\r".code | "\n".code | "\t".code:
				case _: invalid();
			}
		return r;
	}
	function value():Dynamic {
		while (true) {
			var c = next();
			switch c {
				case " ".code | "\r".code | "\n".code | "\t".code:
				case "{".code: return object();
				case "[".code: return array();
				case '"'.code: return string();
				case "t".code: return word("true", true);
				case "f".code: return word("false", false);
				case "n".code: return word("null", null);
				case "-".code | "0".code | "1".code | "2".code | "3".code | "4".code | "5".code | "6".code | "7".code | "8".code | "9".code: return number(c);
				case _: invalid();
			}
		}
	}
	function word(w:String, v:Dynamic):Dynamic {
		var at = pos - 1;
		for (i in 1...w.length)
			if (next() != StringTools.fastCodeAt(w, i)) {
				pos = at + 1;
				invalid();
			}
		return v;
	}
	function object():Dynamic {
		var o = {}, field:Null<String> = null, comma:Null<Bool> = null;
		while (true)
			switch next() {
				case " ".code | "\r".code | "\n".code | "\t".code:
				case "}".code:
					if (field != null || comma == false) invalid();
					return o;
				case ":".code:
					if (field == null) invalid();
					Reflect.setField(o, field, value());
					field = null;
					comma = true;
				case ",".code: if (comma) comma = false else invalid();
				case '"'.code:
					if (field != null || comma) invalid();
					field = string();
				case _: invalid();
			}
	}
	function array():Dynamic {
		var a:Array<Dynamic> = [], comma:Null<Bool> = null;
		while (true)
			switch next() {
				case " ".code | "\r".code | "\n".code | "\t".code:
				case "]".code:
					if (comma == false) invalid();
					return a;
				case ",".code: if (comma) comma = false else invalid();
				case _:
					if (comma) invalid();
					pos--;
					a.push(value());
					comma = true;
			}
	}
	function string():String {
		var start = pos, buf:StringBuf = null, high = -1;
		while (true) {
			var c = next();
			if (c == '"'.code) break;
			if (StringTools.isEof(c)) throw "Unclosed string";
			if (c != "\\".code) {
				if (high >= 0) { buf.addChar(0xFFFD); high = -1; }
				continue;
			}
			if (buf == null) buf = new StringBuf();
			if (pos - start - 1 > 0) buf.addSub(str, start, pos - start - 1);
			c = next();
			if (high >= 0 && c != "u".code) { buf.addChar(0xFFFD); high = -1; }
			switch c {
				case "r".code: buf.addChar("\r".code);
				case "n".code: buf.addChar("\n".code);
				case "t".code: buf.addChar("\t".code);
				case "b".code: buf.addChar(8);
				case "f".code: buf.addChar(12);
				case "/".code | "\\".code | '"'.code: buf.addChar(c);
				case "u".code:
					var uc:Int = Std.parseInt("0x" + str.substr(pos, 4));
					pos += 4;
					if (high >= 0) {
						if (uc >= 0xDC00 && uc <= 0xDFFF) buf.addChar(((high - 0xD800) << 10) + (uc - 0xDC00) + 0x10000);
						else {
							buf.addChar(0xFFFD);
							buf.addChar(uc);
						}
						high = -1;
					} else if (uc >= 0xD800 && uc <= 0xDBFF) high = uc;
					else buf.addChar(uc);
				case _: throw "Invalid escape sequence \\" + String.fromCharCode(c) + " at position " + (pos - 1);
			}
			start = pos;
		}
		if (high >= 0) buf.addChar(0xFFFD);
		if (buf == null) return str.substr(start, pos - start - 1);
		buf.addSub(str, start, pos - start - 1);
		return buf.toString();
	}
	function number(c:Int):Dynamic {
		var start = pos - 1, minus = c == "-".code, digit = !minus, zero = c == "0".code;
		var point = false, e = false, pm = false, end = false;
		inline function bad() throw "Invalid number at position " + start + ": " + str.substr(start, pos - start);
		while (true) {
			switch next() {
				case "0".code:
					if (zero && !point) bad();
					if (minus) {
						minus = false;
						zero = true;
					}
					digit = true;
				case "1".code | "2".code | "3".code | "4".code | "5".code | "6".code | "7".code | "8".code | "9".code:
					if (zero && !point) bad();
					if (minus) minus = false;
					digit = true;
					zero = false;
				case ".".code:
					if (minus || point || e) bad();
					digit = false;
					point = true;
				case "e".code | "E".code:
					if (minus || zero || e) bad();
					digit = false;
					e = true;
				case "+".code | "-".code:
					if (!e || pm) bad();
					digit = false;
					pm = true;
				case _:
					if (!digit) bad();
					pos--;
					end = true;
			}
			if (end) break;
		}
		var f = Std.parseFloat(str.substr(start, pos - start));
		if (point) return f;
		var i = Std.int(f);
		return i == f ? i : f;
	}
	function invalid():Void {
		pos--;
		throw "Invalid char " + StringTools.fastCodeAt(str, pos) + " at position " + pos;
	}
}
