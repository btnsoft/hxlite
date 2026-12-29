import sys.FileSystem;

class Main {
	static function t(n:String, f:Void->Dynamic)
		trace(n, try Std.string(f()) catch (e) "ERR " + e.message);

	static function main() {
		var cwd = Sys.getCwd();
		trace(StringTools.endsWith(cwd, "/"), FileSystem.fullPath(".") + "/" == FileSystem.fullPath(cwd) + "/");
		trace(StringTools.endsWith(Sys.programPath(), "/Main.hx"), FileSystem.fullPath("Main.hx") == Sys.programPath());
		t("absolute", () -> FileSystem.absolutePath("a/./b/../c") == cwd + "a/c");
		t("absolute slash", () -> FileSystem.absolutePath("sub//") == cwd + "sub");
		t("absolute root", () -> FileSystem.absolutePath("/a/../b"));
		t("absolute null", () -> FileSystem.absolutePath(null));

		for (p in ["out/a/b", "out/a/b", "out/c/", "out//d//e", "out/../out/f", "out/g\\h", ".", ""])
			t("create " + p, () -> { FileSystem.createDirectory(p); FileSystem.exists(p); });
		sys.io.File.saveContent("out/file", "12345");
		t("create in a file", () -> { FileSystem.createDirectory("out/file/x"); 0; });
		t("list", () -> { var a = FileSystem.readDirectory("out"); a.sort(Reflect.compare); a; });
		t("list slash", () -> FileSystem.readDirectory("out/a//"));
		t("list empty", () -> FileSystem.readDirectory("out/a/b").length);
		for (p in ["nope", "nope/", "out/file", ""]) {
			t("list " + p, () -> FileSystem.readDirectory(p));
			t("full " + p, () -> StringTools.endsWith(FileSystem.fullPath(p), "/out/file"));
			t("stat " + p, () -> FileSystem.stat(p).size);
		}
		var s = FileSystem.stat("out/file");
		trace(s.size, s.nlink, Type.getClassName(Type.getClass(s.mtime)), Math.abs(s.mtime.getTime() - Date.now().getTime()) < 60000, Reflect.fields(s).join(" "));
		trace(FileSystem.stat("out/a").mode & 448);
		var none:String = null;
		t("null list", () -> FileSystem.readDirectory(none));
		t("null stat", () -> FileSystem.stat(none));
		t("null full", () -> FileSystem.fullPath(none));
		t("null create", () -> { FileSystem.createDirectory(none); 0; });
		FileSystem.deleteFile("out/file");
		for (d in ["out/a/b", "out/a", "out/c", "out/d/e", "out/d", "out/f", "out/g/h", "out/g", "out"])
			FileSystem.deleteDirectory(d);
		trace(FileSystem.exists("out"));
	}
}
