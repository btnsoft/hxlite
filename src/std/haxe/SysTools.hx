package haxe;

class SysTools {
	public static final winMetaCharacters:haxe.ds.ReadOnlyArray<Int> = [for (c in ' ()%!^"<>&|\n\r,;'.split("")) c.charCodeAt(0)];

	public static function quoteUnixArg(argument:String):String {
		if (argument == "") return "''";
		if (!~/[^a-zA-Z0-9_@%+=:,.\/-]/.match(argument)) return argument;
		return "'" + argument.split("'").join("'\"'\"'") + "'";
	}

	public static function quoteWinArg(argument:String, escapeMetaCharacters:Bool):String {
		if (!~/^\/?[^ \t\/\\"]+$/.match(argument)) {
			var quoted = argument == "" || argument.indexOf(" ") >= 0 || argument.indexOf("\t") >= 0 || argument.indexOf("/") > 0;
			var out = new StringBuf(), slashes = 0;
			inline function flush(n:Int) for (_ in 0...n) out.add("\\");
			if (quoted) out.add('"');
			for (ch in argument.split(""))
				if (ch == "\\") slashes++; else {
					flush(ch == '"' ? slashes * 2 : slashes);
					slashes = 0;
					out.add(ch == '"' ? '\\"' : ch);
				}
			flush(quoted ? slashes * 2 : slashes);
			if (quoted) out.add('"');
			argument = out.toString();
		}
		if (!escapeMetaCharacters) return argument;
		return [for (ch in argument.split("")) winMetaCharacters.contains(ch.charCodeAt(0)) ? "^" + ch : ch].join("");
	}
}
