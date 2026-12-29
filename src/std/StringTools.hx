class StringTools {
	public static final winMetaCharacters:haxe.ds.ReadOnlyArray<Int> = [" ".code, "(".code, ")".code, "%".code, "!".code, "^".code, "\"".code, "<".code, ">".code, "&".code, "|".code, "\n".code, "\r".code, ",".code, ";".code];
	public static final MIN_SURROGATE_CODE_POINT = 65536;

	public extern static function urlEncode(s:String):String;
	public extern static function urlDecode(s:String):String;
	public static function htmlEscape(s:String, ?quotes:Bool):String {
		var b = new StringBuf();
		for (i in 0...s.length) {
			var c = s.charAt(i);
			switch c {
				case "&": b.add("&amp;");
				case "<": b.add("&lt;");
				case ">": b.add("&gt;");
				case "\"" if (quotes): b.add("&quot;");
				case "'" if (quotes): b.add("&#039;");
				case _: b.add(c);
			}
		}
		return b.toString();
	}
	public static function htmlUnescape(s:String):String
		return s.split("&gt;").join(">").split("&lt;").join("<").split("&quot;").join("\"").split("&#039;").join("'").split("&amp;").join("&");
	public static inline function contains(s:String, value:String):Bool return s.indexOf(value) != -1;
	public static function startsWith(s:String, start:String):Bool return s.length >= start.length && s.substr(0, start.length) == start;
	public static function endsWith(s:String, end:String):Bool {
		var n = end.length;
		return s.length >= n && s.substr(s.length - n, n) == end;
	}
	public static function isSpace(s:String, pos:Int):Bool {
		var c = s.charCodeAt(pos);
		return c != null && ((c > 8 && c < 14) || c == 32);
	}
	public static function ltrim(s:String):String {
		var i = 0, n = s.length;
		while (i < n && isSpace(s, i)) i++;
		return i > 0 ? s.substr(i, n - i) : s;
	}
	public static function rtrim(s:String):String {
		var n = s.length, i = n;
		while (i > 0 && isSpace(s, i - 1)) i--;
		return i < n ? s.substr(0, i) : s;
	}
	public static function trim(s:String):String return ltrim(rtrim(s));
	public static function lpad(s:String, c:String, l:Int):String {
		if (c.length <= 0) return s;
		var b = new StringBuf(), need = l - s.length;
		while (b.length < need) b.add(c);
		b.add(s);
		return b.toString();
	}
	public static function rpad(s:String, c:String, l:Int):String {
		if (c.length <= 0) return s;
		var b = new StringBuf();
		b.add(s);
		while (b.length < l) b.add(c);
		return b.toString();
	}
	public static function replace(s:String, sub:String, by:String):String return s.split(sub).join(by);
	public static function hex(n:Int, ?digits:Int):String {
		var s = "", chars = "0123456789ABCDEF";
		do {
			s = chars.charAt(n & 15) + s;
			n >>>= 4;
		} while (n > 0);
		if (digits != null) while (s.length < digits) s = "0" + s;
		return s;
	}
	@:deprecated('StringTools.quoteUnixArg() is deprecated. Use haxe.SysTools.quoteUnixArg() instead.')
	public static function quoteUnixArg(argument:String):String return haxe.SysTools.quoteUnixArg(argument);
	@:deprecated('StringTools.quoteWinArg() is deprecated. Use haxe.SysTools.quoteWinArg() instead.')
	public static function quoteWinArg(argument:String, escapeMetaCharacters:Bool):String return haxe.SysTools.quoteWinArg(argument, escapeMetaCharacters);
	/* past the end the code is null, which is what isEof looks for */
	public static function fastCodeAt(s:String, index:Int):Int return s.charCodeAt(index);
	public static function unsafeCodeAt(s:String, index:Int):Int return s.charCodeAt(index);
	public static inline function iterator(s:String):haxe.iterators.StringIterator return new haxe.iterators.StringIterator(s);
	public static inline function keyValueIterator(s:String):haxe.iterators.StringKeyValueIterator return new haxe.iterators.StringKeyValueIterator(s);
	public static inline function isEof(c:Int):Bool return (c : Null<Int>) == null;
}
