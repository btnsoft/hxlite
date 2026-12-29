import sys.FileSystem as F;
import sys.io.File;
class Main {
	static function t(n:String, f:Void->Dynamic) trace(n, try Std.string(f()) catch (e) "ERR " + e.message);
	static function ls(p:String) { var a = F.readDirectory(p); a.sort(Reflect.compare); return a; }
	static function main() {
		var d = "çığ_日本_😀";
		F.createDirectory(d + "/içi");
		File.saveContent(d + "/ş.txt", "ğ");
		t("list", () -> ls(d));
		t("read", () -> File.getContent(d + "/ş.txt"));
		t("exists", () -> [F.exists(d), F.isDirectory(d + "/içi"), F.exists(d + "/yok")]);
		t("full", () -> StringTools.endsWith(F.fullPath(d + "/ş.txt"), "ş.txt"));
		t("missing", () -> F.stat(d + "/yok"));
		t("rename", () -> { F.rename(d + "/ş.txt", d + "/ü.txt"); ls(d); });
		File.saveContent(d + "/v", "2");
		t("rename over a file", () -> { F.rename(d + "/v", d + "/ü.txt"); File.getContent(d + "/ü.txt") + ls(d); });
		F.createDirectory(d + "/boş");
		F.createDirectory(d + "/dolu/x");
		t("rename missing", () -> { F.rename("yok", "yok2"); 0; });
		t("rename dir over empty", () -> { F.rename(d + "/içi", d + "/boş"); ls(d); });
		t("delete file twice", () -> { F.deleteFile(d + "/ü.txt"); F.deleteFile(d + "/ü.txt"); 0; });
		trace(ls(d));
		for (x in ["/dolu/x", "/dolu", "/boş", "/içi", ""]) if (F.exists(d + x)) F.deleteDirectory(d + x);
		trace(F.exists(d));
	}
}
