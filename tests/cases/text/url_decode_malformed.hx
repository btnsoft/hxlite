class Main {
	static function main()
		for (s in ["100%", "a%zz", "%4", "%41%", "%E9", "%C3x", "%C3%A9", "%E2%82%AC", "%F0%9F%98%80", "%E2%82", "a+b%20c", "%%41"])
			trace(s + " " + (try StringTools.urlDecode(s) catch (e) "EXC " + e.message));
}
