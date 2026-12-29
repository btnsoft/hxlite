import sys.io.*; import sys.FileSystem; import haxe.io.*;
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e));
static function l(...r:Dynamic):Array<Dynamic> return r.toArray();
static function main() {
 var p = "tmp_a.txt";
 t("save", () -> { File.saveContent(p, "héllo\nline2\r\nx"); File.getContent(p).length; });
 t("bytes", () -> File.getBytes(p).toHex()); t("sb", () -> { File.saveBytes(p, Bytes.ofHex("00ff10")); File.getBytes(p).toHex(); });
 t("app", () -> { var o = File.append(p); o.writeString("zz"); o.close(); File.getBytes(p).toHex(); });
 t("w", () -> { var o = File.write(p); o.writeString("abcdef"); l(o.tell(), { o.seek(1, SeekBegin); o.writeByte(88); o.tell(); }, { o.seek(0, SeekEnd); o.writeString("!"); o.close(); File.getContent(p); }); });
 t("upd", () -> { var o = File.update(p); o.seek(2, SeekBegin); o.writeString("YY"); o.close(); File.getContent(p); });
 t("r", () -> { var i = File.read(p); l(i.readByte(), i.tell(), i.eof(), { i.seek(-1, SeekEnd); i.readByte(); }, i.eof(), try i.readByte() catch (e:Eof) "Eof", i.eof(), { i.seek(1, SeekBegin); i.seek(1, SeekCur); i.readString(2); }, i.readAll().toString(), { i.close(); 0; }); });
 t("lines", () -> { File.saveContent(p, "a\nb\r\n\nc"); var i = File.read(p, false), r = []; try while (true) r.push(i.readLine()) catch (e:Eof) {} i.close(); r; });
 t("copy", () -> { File.copy(p, "tmp_b.txt"); File.getContent("tmp_b.txt") == File.getContent(p); }); t("ex", () -> l(FileSystem.exists(p), FileSystem.exists("nope"), FileSystem.isDirectory("."), FileSystem.isDirectory(p)));
 t("ren", () -> { FileSystem.rename("tmp_b.txt", "tmp_c.txt"); l(FileSystem.exists("tmp_b.txt"), FileSystem.exists("tmp_c.txt")); }); t("del", () -> { FileSystem.deleteFile("tmp_c.txt"); FileSystem.deleteFile(p); FileSystem.exists(p); });
 t("no", () -> File.getContent("nope/x")); t("no2", () -> File.read("nope")); t("no3", () -> { FileSystem.deleteFile("nope"); 0; }); t("no4", () -> { File.saveContent("nope/x", ""); 0; }); t("no5", () -> File.getBytes("nope")); t("no6", () -> FileSystem.isDirectory("nope")); t("no7", () -> { FileSystem.rename("nope", "b"); 0; });
 Sys.print("a"); Sys.print(null); Sys.println([1]); Sys.stdout().writeString("so\n"); Sys.stdout().flush();
}}
