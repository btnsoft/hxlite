package haxe.io;

class Path {
	public var dir:Null<String>;
	public var file:String;
	public var ext:Null<String>;
	public var backslash:Bool;

	public function new(path:String) {
		switch path {
			case "..", ".":
				dir = path;
				file = "";
				return;
		}
		var a = path.lastIndexOf("/"), b = path.lastIndexOf("\\");
		if (a < b) backslash = true;
		var cut = a < b ? b : a;
		dir = cut < 0 ? null : path.substr(0, cut);
		path = path.substr(cut + 1);
		var dot = path.lastIndexOf(".");
		ext = dot < 0 ? null : path.substr(dot + 1);
		file = dot < 0 ? path : path.substr(0, dot);
	}
	public function toString():String
		return (dir == null ? "" : dir + (backslash ? "\\" : "/")) + file + (ext == null ? "" : "." + ext);

	public static function withoutExtension(path:String):String {
		var p = new Path(path);
		p.ext = null;
		return p.toString();
	}
	public static function withoutDirectory(path):String {
		var p = new Path(path);
		p.dir = null;
		return p.toString();
	}
	public static function directory(path):String {
		var p = new Path(path);
		return p.dir == null ? "" : p.dir;
	}
	public static function extension(path):String {
		var p = new Path(path);
		return p.ext == null ? "" : p.ext;
	}
	public static function withExtension(path, ext):String {
		var p = new Path(path);
		p.ext = ext;
		return p.toString();
	}
	public static function join(paths:Array<String>):String {
		var ps = paths.filter(s -> s != null && s != "");
		if (ps.length == 0) return "";
		var p = ps[0];
		for (i in 1...ps.length) p = addTrailingSlash(p) + ps[i];
		return normalize(p);
	}
	public static function normalize(path:String):String {
		path = path.split("\\").join("/");
		if (path == "/") return "/";
		var out = [];
		for (t in path.split("/")) {
			if (t == ".." && out.length > 0 && out[out.length - 1] != "..") out.pop();
			else if (t == "") {
				if (out.length > 0 || path.charAt(0) == "/") out.push(t);
			} else if (t != ".") out.push(t);
		}
		var s = out.join("/"), b = new StringBuf(), colon = false, slash = false;
		for (i in 0...s.length)
			switch s.charAt(i) {
				case ":":
					b.add(":");
					colon = true;
				case "/" if (!colon): slash = true;
				case c:
					colon = false;
					if (slash) {
						b.add("/");
						slash = false;
					}
					b.add(c);
			}
		return b.toString();
	}
	public static function addTrailingSlash(path:String):String {
		if (path.length == 0) return "/";
		var a = path.lastIndexOf("/"), b = path.lastIndexOf("\\");
		return a < b ? (b != path.length - 1 ? path + "\\" : path) : a != path.length - 1 ? path + "/" : path;
	}
	@:require(haxe_ver >= 3.1)
	public static function removeTrailingSlashes(path:String):String {
		while (path.length > 0 && (path.charAt(path.length - 1) == "/" || path.charAt(path.length - 1) == "\\")) path = path.substr(0, -1);
		return path;
	}
	@:require(haxe_ver >= 3.2)
	public static function isAbsolute(path:String):Bool
		return StringTools.startsWith(path, "/") || path.charAt(1) == ":" || StringTools.startsWith(path, "\\\\");

	/* Characters a file name should not carry are written as "-x" and their decimal code. */
	private static function escape(path:String, allowSlashes:Bool = false):String {
		var out = new StringBuf();
		for (i in 0...path.length) {
			var c = path.charAt(i), kept = ~/^[A-Za-z0-9_.]$/.match(c) || (allowSlashes && (c == "/" || c == "\\"));
			out.add(kept ? c : "-x" + path.charCodeAt(i));
		}
		return out.toString();
	}
	private static function unescape(path:String):String
		return ~/-x([0-9][0-9])/g.map(path, r -> String.fromCharCode(Std.parseInt(r.matched(1))));
}
