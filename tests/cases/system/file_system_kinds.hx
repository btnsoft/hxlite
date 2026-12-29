import sys.FileSystem as F;
class Main {
	static function t(n:String, f:Void->Dynamic) trace(n, try Std.string(f()) catch (e) "ERR " + e.message);
	static function main() {
		F.createDirectory("d/e"); sys.io.File.saveContent("d/f", "1");
		for (p in ["d", "d/", "d//", "d/f", "d/f/", "d/e/", "", ".", "/", "no", "no/", "d/no", "d/f/x"]) { t("exists " + p, () -> F.exists(p)); t("isDirectory " + p, () -> F.isDirectory(p)); }
		t("rmdir file", () -> { F.deleteDirectory("d/f"); 0; }); t("rm dir", () -> { F.deleteFile("d/e"); 0; }); t("rmdir none", () -> { F.deleteDirectory("no"); 0; }); t("rm none", () -> { F.deleteFile("no"); 0; });
		t("rmdir full", () -> { F.deleteDirectory("d"); 0; }); t("rm slash", () -> { F.deleteFile("d/f/"); 0; }); t("rmdir slash", () -> { F.deleteDirectory("d/e/"); F.exists("d/e"); }); t("rmdir empty", () -> { F.deleteDirectory(""); 0; }); t("rm empty", () -> { F.deleteFile(""); 0; });
		var n:String = null; t("null", () -> F.exists(n)); t("null", () -> F.isDirectory(n)); t("null", () -> { F.deleteDirectory(n); 0; });
		F.rename("d/f", "d/g"); t("renamed", () -> [F.exists("d/f"), F.exists("d/g")]); F.deleteFile("d/g"); F.deleteDirectory("d"); trace(F.exists("d"));
	}
}
