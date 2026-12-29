class EReg {
	var r:Dynamic;
	var text:String;
	var global:Bool;
	var last:Null<String>;
	var groups:Null<Array<Int>>;

	static function compile(r:String, opt:String):Dynamic;
	static function badOffset():Void;
	static function checkReplacement(p:Dynamic, by:String):Null<String>;
	static function isGlobal(p:Dynamic):Bool;
	// Eval keeps all captures as byte offsets, even when matchSub cuts
	// through a character. Only matchedPos exposes character positions.
	static function exec(p:Dynamic, s:String, from:Int, len:Int):Null<Array<Int>>;
	static function byteLength(s:String):Int;
	static function byteSlice(s:String, from:Int, to:Int):String;
	static function charPos(s:String, offset:Int):Int;
	static function isBoundary(s:String, offset:Int):Bool;

	public function new(r:String, opt:String) {
		this.r = compile(r, opt);
		text = "~/" + r + "/" + opt;
		global = isGlobal(this.r);
	}
	static inline function need(s:Null<String>) if (s == null) throw "Null Access";
	public function match(s:String):Bool {
		need(s);
		groups = exec(r, s, 0, -1);
		last = s;
		return groups != null;
	}
	function pos(n:Int):Int {
		if ((n : Null<Int>) == null) throw "Null Access";
		if (groups == null) throw "Invalid regex operation because no match was made";
		if (n < 0 || n >= (groups.length >> 1)) throw "Invalid group";
		return groups[n * 2];
	}
	public function matched(n:Int):String {
		var p = pos(n);
		return p < 0 ? null : byteSlice(last, p, groups[n * 2 + 1]);
	}
	public function matchedLeft():String {
		var start = pos(0);
		return byteSlice(last, 0, start);
	}
	public function matchedRight():String {
		pos(0);
		return byteSlice(last, groups[1], byteLength(last));
	}
	public function matchedPos():{pos:Int, len:Int} {
		var p = charPos(last, pos(0));
		return {pos: p, len: charPos(last, groups[1]) - p};
	}
	public function matchSub(s:String, pos:Int, len:Int = -1):Bool {
		need(s);
		if ((pos : Null<Int>) == null) throw "Null Access";
		// On eval, matchSub accepts byte ranges and matchedPos reports characters.
		var g = exec(r, s, pos, len);
		if (g == null) return false;
		groups = g;
		last = s;
		return true;
	}

	/* A match at the very end closes the list; text after it is not reported. */
	public function split(s:String):Array<String> {
		need(s);
		var size = byteLength(s);
		if (size == 0) return [""];
		var out = [], copied = 0, at = 0;
		while (true) {
			var g = exec(r, s, at, -1);
			if (g == null) break;
			out.push(byteSlice(s, copied, g[0]));
			copied = g[1];
			at = at == copied ? copied + 1 : copied;
			if (at >= size) {
				out.push("");
				return out;
			}
			if (!global) break;
		}
		out.push(byteSlice(s, copied, size));
		return out;
	}
	public function replace(s:String, by:String):String {
		need(s);
		if (by == null) throw "Null Access";
		var program = checkReplacement(r, by);
		return map0(s, true, g -> fill(s, by, g, program));
	}
	/* $1 is a group, $& the match, $` and $' what is around it, $+ the last group, $$ a dollar sign */
	static function fill(s:String, by:String, g:Array<Int>, program:Null<String>):String {
		var b = new StringBuf(), i = 0, n = by.length;
		function part(from:Int, to:Int) if (from >= 0) b.add(byteSlice(s, from, to));
		while (i < n) {
			var at = by.indexOf("$", i);
			if (at < 0 || at == n - 1) break;
			b.add(by.substring(i, at));
			i = at + 2;
			switch by.charAt(at + 1) {
				case "$": b.add("$");
				case "&": part(g[0], g[1]);
				case "`": part(0, g[0]);
				case "'": part(g[1], byteLength(s));
				case "!":
				case "+":
					var k = g.length - 2;
					while (g[k] < 0) k -= 2;
					part(g[k], g[k + 1]);
				case c if (c >= "0" && c <= "9"):
					while (i < n && by.charAt(i) >= "0" && by.charAt(i) <= "9") i++;
					var k = Std.parseInt(by.substring(at + 1, i));
					if (k == 0) b.add(program) else part(g[k * 2], g[k * 2 + 1]);
				case _: i--;
			}
		}
		b.add(by.substr(i));
		return b.toString();
	}
	function map0(s:String, replacing:Bool, f:Array<Int>->String):String {
		var b = new StringBuf(), at = 0, copied = 0;
		var size = byteLength(s);
		while (at < size || (replacing && at == size)) {
			var g = exec(r, s, at, -1);
			if (g == null) break;
			b.add(byteSlice(s, copied, g[0]));
			b.add(f(g));
			copied = g[1];
			if (!global) break;
			at = copied;
			if (g[1] == g[0]) {
				if (at == size) break;
				// map validates its next offset, replace accepts raw bytes.
				if (!replacing && !isBoundary(s, at + 1)) badOffset();
				b.add(byteSlice(s, at, at + 1));
				copied = ++at;
			}
		}
		if (copied < size) b.add(byteSlice(s, copied, size));
		return b.toString();
	}
	public function map(s:String, f:EReg->String):String {
		need(s);
		var result = map0(s, false, g -> {
			groups = g;
			last = s;
			var replacement = f(this);
			need(replacement);
			return replacement;
		});
		last = null;
		groups = null;
		return result;
	}

	public static function escape(s:String):String {
		need(s);
		var b = new StringBuf();
		for (i in 0...s.length) {
			var c = s.charAt(i);
			if ("\\^$.?*+[]".indexOf(c) >= 0) b.add("\\");
			b.add(c);
		}
		return b.toString();
	}
}
