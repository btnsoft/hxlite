package haxe.zip;

import haxe.ds.List;
import haxe.zip.Entry;

class Writer {
	var o:haxe.io.Output;
	/* what the directory at the end repeats */
	var files:List<{name:String, compressed:Bool, clen:Int, size:Int, crc:Int, date:Date, fields:haxe.io.Bytes}> = new List();

	public function new(o:haxe.io.Output) this.o = o;

	function shorts(all:Array<Int>) for (v in all) o.writeUInt16(v);
	function writeZipDate(d:Date) shorts([
		d.getHours() << 11 | d.getMinutes() << 5 | d.getSeconds() >> 1,
		(d.getFullYear() - 1980) << 9 | (d.getMonth() + 1) << 5 | d.getDate()
	]);
	static function pack(fields:Null<List<ExtraField>>) {
		var b = new haxe.io.BytesOutput();
		if (fields != null) for (f in fields) switch (f) {
			case FUtf8:
			case FUnknown(tag, bytes):
				b.writeUInt16(tag);
				b.writeUInt16(bytes.length);
				b.write(bytes);
			case FInfoZipUnicodePath(name, crc):
				var s = haxe.io.Bytes.ofString(name);
				b.writeUInt16(0x7075);
				b.writeUInt16(s.length + 5);
				b.writeByte(1);
				b.writeInt32(crc);
				b.write(s);
		}
		return b.getBytes();
	}
	public function writeEntryHeader(f:Entry) {
		if (f.data == null) {
			f.data = haxe.io.Bytes.alloc(0);
			f.fileSize = f.dataSize = f.crc32 = 0;
			f.compressed = false;
		} else {
			if (f.crc32 == null) {
				if (f.compressed) throw "CRC32 must be processed before compression";
				f.crc32 = haxe.crypto.Crc32.make(f.data);
			}
			f.dataSize = f.data.length;
			if (!f.compressed) f.fileSize = f.dataSize;
		}
		var utf8 = f.extraFields != null && Lambda.has(f.extraFields, FUtf8), fields = pack(f.extraFields);
		o.writeInt32(0x04034B50);
		shorts([20, utf8 ? 0x800 : 0, f.compressed ? 8 : 0]);
		writeZipDate(f.fileTime);
		for (v in [f.crc32, f.dataSize, f.fileSize]) o.writeInt32(v);
		shorts([f.fileName.length, fields.length]);
		o.writeString(f.fileName);
		o.write(fields);
		files.add({name: f.fileName, compressed: f.compressed, clen: f.dataSize, size: f.fileSize, crc: f.crc32, date: f.fileTime, fields: fields});
	}
	public function write(files:List<Entry>) {
		for (f in files) {
			writeEntryHeader(f);
			o.writeFullBytes(f.data, 0, f.data.length);
		}
		writeCDR();
	}
	public function writeCDR() {
		var size = 0, offset = 0;
		for (f in files) {
			o.writeInt32(0x02014B50);
			shorts([20, 20, 0, f.compressed ? 8 : 0]);
			writeZipDate(f.date);
			for (v in [f.crc, f.clen, f.size]) o.writeInt32(v);
			/* name, fields, comment, disk, internal attributes */
			shorts([f.name.length, f.fields.length, 0, 0, 0]);
			o.writeInt32(0);
			o.writeInt32(offset);
			o.writeString(f.name);
			o.write(f.fields);
			var both = f.name.length + f.fields.length;
			size += 46 + both;
			offset += 30 + both + f.clen;
		}
		o.writeInt32(0x06054B50);
		shorts([0, 0, files.length, files.length]);
		o.writeInt32(size);
		o.writeInt32(offset);
		o.writeUInt16(0);
	}
}
