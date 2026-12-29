class Main {
	static function t(r:EReg, s:String, by:String) Sys.println(by + " => " + (try r.replace(s, by) catch (e) "EXC " + e.message));
	static function main() {
		for (by in ["$1", "$2", "$01", "$1x", "$$", "$$1", "$&", "[$`]", "[$']", "$+", "$!1", "$x", "$", "a$", "$ 1", "é$1é", "$2$1", "$1$", "$é", "a$$b$$", "$+$", ""])
			t(~/(b)(c)?/g, "abcdbé", by);
		for (by in ["$$", "$&", "[$`]", "[$']", "$x", "$", "é$é", "x$"]) t(~/b|é/g, "abcdbé", by);
		t(~/(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)/, "abcdefghijk", "$10$1");
		t(~/^/g, "ab", "$&x$'");
	}
}

