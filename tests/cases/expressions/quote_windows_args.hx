class Main {
	static function main()
		for (s in ["", "a", "a b", "a\\b", "a\"b", "/x", "a/b", "a\\", "a b\\", "\tq", "a&b", "a\\\"b"])
			trace(s, haxe.SysTools.quoteWinArg(s, false), haxe.SysTools.quoteWinArg(s, true), haxe.SysTools.quoteUnixArg(s));
}
