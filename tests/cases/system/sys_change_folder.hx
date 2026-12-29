class Main {
	static function t(n:String, f:Void->Dynamic)
		trace(n, try Std.string(f()) catch (e) "ERR " + e.message);

	static function main() {
		var start = Sys.getCwd(), none:String = null;
		sys.FileSystem.createDirectory("inner/deep");
		sys.io.File.saveContent("file", "x");
		t("enter", () -> { Sys.setCwd("inner"); Sys.getCwd() == start + "inner/"; });
		t("relative", () -> [sys.FileSystem.exists("deep"), sys.FileSystem.exists("file"), sys.FileSystem.absolutePath("deep") == start + "inner/deep"]);
		t("command", () -> { sys.io.File.saveContent("here", ""); Sys.command("ls"); });
		t("up", () -> { Sys.setCwd(".."); Sys.getCwd() == start; });
		t("cd command", () -> { var r = Sys.command("cd inner/deep"); var o = Sys.getCwd() == start + "inner/deep/"; Sys.setCwd(start); r + " " + o; });
		t("cd with arguments", () -> { var r = Sys.command("cd", ["inner"]); var o = Sys.getCwd() == start + "inner/"; Sys.setCwd(start); r + " " + o; });
		t("cd in a child", () -> { Sys.command(" cd inner; ls"); Sys.getCwd() == start; });
		for (p in ["nope", "file", ""])
			t("enter " + p, () -> { Sys.setCwd(p); 0; });
		t("null", () -> { Sys.setCwd(none); 0; });
		trace(Sys.getCwd() == start, Sys.executablePath() == Sys.programPath());
		sys.FileSystem.deleteFile("file");
		sys.FileSystem.deleteFile("inner/here");
		sys.FileSystem.deleteDirectory("inner/deep");
		sys.FileSystem.deleteDirectory("inner");
	}
}
