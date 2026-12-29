import haxe.zip.*; import haxe.zip.Entry; import haxe.io.*;
class Main { static function main() {
	var texts = ["", "a", "hello hello hello hello", [for (i in 0...3000) "line " + (i * 7919 % 1013)].join("\n"), StringTools.rpad("", "ab", 70000)];
	for (t in texts) for (l in [0, 1, 6, 9]) { var b = Bytes.ofString(t), z = Compress.run(b, l); Sys.println(z.get(0) + " " + z.get(1) + " " + (Uncompress.run(z).compare(b) == 0) + " " + (InflateImpl.run(new BytesInput(z)).compare(b) == 0)); }
	var files = new haxe.ds.List<Entry>(), d = new Date(2020, 1, 3, 4, 5, 6);
	for (n in ["a.txt", "b/c.txt"]) { var data = Bytes.ofString(n + texts[2]); var e:Entry = {fileName: n, fileSize: data.length, fileTime: d, compressed: false, dataSize: data.length, data: data, crc32: haxe.crypto.Crc32.make(data), extraFields: null}; if (n == "a.txt") e.extraFields = Lambda.list([FUtf8, FUnknown(7, Bytes.ofString("x")), FInfoZipUnicodePath("ü", 5)]); files.add(e); }
	var o = new BytesOutput(); new Writer(o).write(files); var plain = o.getBytes(); Sys.println(plain.toHex());
	for (e in files) Tools.compress(e, 9); o = new BytesOutput(); new Writer(o).write(files); 
	for (z in [plain, o.getBytes()]) for (e in Reader.readZip(new BytesInput(z))) Sys.println([e.fileName, e.fileSize, e.fileTime, e.compressed, Reader.unzip(e).toString(), e.crc32, Lambda.array(e.extraFields)]);
	try Reader.readZip(new BytesInput(Bytes.ofString("nope..."))) catch (e) Sys.println(e.message);
} }
