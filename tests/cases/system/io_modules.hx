import haxe.io.*;
class Up extends Output { public var s = ""; public function new() {} override function writeByte(c:Int) s += String.fromCharCode(c).toUpperCase(); }
class One extends Input { var i = 0; var s:String; public function new(s) this.s = s; override function readByte() { if (i >= s.length) throw new Eof(); return StringTools.fastCodeAt(s, i++); } }
class Main { static function l(...r:Dynamic):Array<Dynamic> return r.toArray(); static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e) + "/" + e.message);
static function main() {
 t("up", () -> { var u = new Up(); u.writeString("héy"); u.writeInt32(0x41424344); u.bigEndian = true; u.writeInt32(0x41424344); u.s; });
 t("one", () -> new One("abc\r\ndef\n\nx").readLine());
 t("lines", () -> { var o = new One("abc\r\ndef\n\nx"), r = []; try while (true) r.push(o.readLine()) catch (e:Eof) {} r; });
 t("until", () -> new One("abc;def").readUntil(";".code));
 t("untileof", () -> new One("abc").readUntil(";".code));
 t("all", () -> new One("hello").readAll()); t("all2", () -> new One("hello").readAll(2));
 t("str", () -> new One("hello").readString(3)); t("strout", () -> new One("hello").readString(9));
 t("full", () -> { var b = Bytes.alloc(4); new One("hello").readFullBytes(b, 0, 4); b; });
 t("bytes", () -> { var b = Bytes.alloc(9); new One("hello").readBytes(b, 0, 9); });
 t("bytesout", () -> { var b = Bytes.alloc(2); new One("hello").readBytes(b, 0, 9); });
 var nums = () -> { var o = new BytesOutput(); o.writeInt8(-5); o.writeInt16(-300); o.writeUInt16(65000); o.writeInt24(-70000); o.writeUInt24(16000000); o.writeInt32(-7); o.writeFloat(1.5); o.writeDouble(-2.25); o; };
 t("nums", () -> nums().getBytes().toHex());
 t("back", () -> { var i = new BytesInput(nums().getBytes()); l(i.readInt8(), i.readInt16(), i.readUInt16(), i.readInt24(), i.readUInt24(), i.readInt32(), i.readFloat(), i.readDouble(), i.position, i.length); });
 t("be", () -> { var o = new BytesOutput(); o.bigEndian = true; o.writeInt16(-300); o.writeUInt24(16000000); o.writeFloat(1.5); o.writeDouble(-2.25); var i = new BytesInput(o.getBytes()); i.bigEndian = true; o.getBytes().toHex() + l(i.readInt16(), i.readUInt24(), i.readFloat(), i.readDouble()); });
 t("ov8", () -> { new BytesOutput().writeInt8(200); 0; }); t("ov16", () -> { new BytesOutput().writeInt16(40000); 0; }); t("ovu16", () -> { new BytesOutput().writeUInt16(-1); 0; }); t("ov24", () -> { new BytesOutput().writeInt24(0x800000); 0; }); t("ovu24", () -> { new BytesOutput().writeUInt24(-1); 0; });
 t("pos", () -> { var i = new BytesInput(Bytes.ofString("hello"), 1, 3); var r:Array<Dynamic> = [i.position, i.length]; i.position = 2; r.push(i.readByte()); i.position = 99; r.push(i.position); r; });
 t("eof", () -> new BytesInput(Bytes.alloc(0)).readByte());
 t("wi", () -> { var o = new BytesOutput(); o.writeInput(new One("some text")); o.getBytes(); });
 t("wfull", () -> { var o = new BytesOutput(); o.writeFullBytes(Bytes.ofString("hello"), 1, 3); o.write(Bytes.ofString("Z")); o.prepare(5); o.flush(); o.close(); o.length + o.getBytes().toString(); });
 t("si", () -> new StringInput("a\nb").readLine());
 t("bi", () -> { var b = new BufferInput(new One("hello world"), Bytes.alloc(4)); var r:Array<Dynamic> = [b.readByte(), b.available, b.pos]; b.refill(); r.push(b.readString(3)); r.push(b.readAll().toString()); r; });
 t("err", () -> { var e = haxe.io.Error.Custom("x"); [haxe.io.Error.Blocked, haxe.io.Error.Overflow, haxe.io.Error.OutsideBounds, e]; });
 t("eofs", () -> new Eof());
 t("bb", () -> { var b = new BytesBuffer(); b.addByte(300); b.addInt32(1); b.addFloat(1); b.addDouble(1); b.addInt64(7); b.addString("é"); b.length + b.getBytes().toHex(); });
 t("path", () -> [for (p in ["/a/b.c", "a.b/c", "x", "", ".x", "a/", "c:\\d\\e.f", "a/b.c.d"]) { var q = new Path(p); l(q.dir, q.file, q.ext, q.backslash, q.toString()); }]);
 t("norm", () -> [for (p in ["a/./b/../c", "/../a", "a//b", "../../x/..", "http://x/a", "a:/b", "", "/", ".", "a/..", "\\a\\b", "./a", "../a/../../b", "a/b/"]) Path.normalize(p)]);
 t("join", () -> [Path.join(["a", "", "b"]), Path.join([]), Path.join(["a/", "../b"]), Path.join(["", ""]), Path.addTrailingSlash("a\\b"), Path.addTrailingSlash(""), Path.removeTrailingSlashes("a//"), Path.removeTrailingSlashes("/")]);
 t("abs", () -> [Path.isAbsolute("/a"), Path.isAbsolute("c:a"), Path.isAbsolute("\\\\x"), Path.isAbsolute("a")]);
 t("wo", () -> [Path.withoutDirectory("a/b.c"), Path.withoutExtension("a/b.c"), Path.withExtension("a/b", "x"), Path.withExtension("a/b.c", null), Path.directory("x"), Path.extension("a"), Path.extension("a.")]);
 var arr = [0.5, -1, 300, 70000.7];
 t("f32", () -> { var a = Float32Array.fromArray(arr); l(a.length, a[0], a[3], a.view.byteLength, a.sub(1, 2)[0], a.subarray(1)[0], [for (i in 0...a.length) a[i]]); });
 t("u8", () -> { var a = UInt8Array.fromArray([1, 2, 300]); a[0] = -1; l(a[0], a[2], a.length, a.view.buffer.toHex(), a.getData() == null); });
 t("u16", () -> { var a = UInt16Array.fromArray([1, 2, 70000]); a[0] = -1; l(a[0], a[2], a.length, a.view.buffer.toHex()); });
 t("i32", () -> { var a = Int32Array.fromArray([1, 2, -3]); l(a[0], a[2], a.length, a.view.buffer.toHex(), a[7]); });
 t("u32", () -> { var a = UInt32Array.fromArray([1, 2, -3]); l(a[0], a[2], a.length, a.view.buffer.toHex()); });
 t("f64", () -> { var a = new Float64Array(2); a[1] = 1.25; a[5] = 3; l([for (i in 0...a.length) a[i]], a.view.buffer.toHex()); });
 t("ab", () -> { var a = ArrayBufferView.fromBytes(Bytes.alloc(8), 2, 4); l(a.byteOffset, a.byteLength, a.sub(1).byteLength, a.subarray(1, 3).byteOffset); });
 t("fb", () -> { var a = UInt16Array.fromBytes(Bytes.ofHex("0100020003"), 0, 2); [for (i in 0...a.length) a[i]]; });
 t("fbo", () -> { var a = UInt16Array.fromBytes(Bytes.ofHex("0100020003"), 1, 9); [for (i in 0...a.length) a[i]]; });
 t("fbd", () -> { var a = Int32Array.fromBytes(Bytes.ofHex("0100020003")); [for (i in 0...a.length) a[i]]; });
}}
