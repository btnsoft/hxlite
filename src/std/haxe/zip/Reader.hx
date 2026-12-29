package haxe.zip;

import haxe.ds.List;
import haxe.io.Bytes;
import haxe.zip.Entry;

class Reader {
	static inline final LOCAL = 0x04034B50;
	static inline final CENTRAL = 0x02014B50;
	static inline final END = 0x06054B50;
	static inline final DESCRIPTOR = 0x08074B50;

	var i:haxe.io.Input;

	public function new(i) this.i = i;

	function readZipDate() {
		var time = i.readUInt16(), day = i.readUInt16();
		return new Date((day >> 9) + 1980, (day >> 5 & 15) - 1, day & 31, time >> 11, time >> 5 & 63, (time & 31) << 1);
	}
	function readExtraFields(length:Int) {
		var fields = new List();
		while (length > 0) {
			if (length < 4) throw "Invalid extra fields data";
			var tag = i.readUInt16(), n = i.readUInt16();
			if (length < n) throw "Invalid extra fields data";
			var data = i.read(n);
			fields.add(tag == 0x7075 && n > 4 && data.get(0) == 1 ? FInfoZipUnicodePath(data.getString(5, n - 5), data.getInt32(1)) : FUnknown(tag, data));
			length -= 4 + n;
		}
		return fields;
	}
	public function readEntryHeader():Entry {
		switch (i.readInt32()) {
			case LOCAL:
			case CENTRAL, END: return null;
			case _: throw "Invalid Zip Data";
		}
		i.readUInt16();
		var flags = i.readUInt16();
		if (flags & 0xF7F1 != 0) throw "Unsupported flags " + flags;
		var method = i.readUInt16();
		if (method != 0 && method != 8) throw "Unsupported compression " + method;
		var time = readZipDate(), crc:Null<Int> = i.readInt32(), packed = i.readInt32(), size = i.readInt32();
		var nname = i.readInt16(), nextra = i.readInt16(), name = i.readString(nname), extra = readExtraFields(nextra);
		if (flags & 0x800 != 0) extra.push(FUtf8);
		/* the checksum follows the data instead */
		if (flags & 8 != 0) crc = null;
		return {fileName: name, fileSize: size, fileTime: time, compressed: method != 0, dataSize: packed, data: null, crc32: crc, extraFields: extra};
	}
	function readUnsized(e:Entry) {
		if (e.compressed) {
			var z = new InflateImpl(i, false, false), all = new haxe.io.BytesBuffer(), part = Bytes.alloc(65536), n;
			do {
				n = z.readBytes(part, 0, part.length);
				all.addBytes(part, 0, n);
			} while (n == part.length);
			e.data = all.getBytes();
		} else e.data = i.read(e.dataSize);
		e.crc32 = i.readInt32();
		if (e.crc32 == DESCRIPTOR) e.crc32 = i.readInt32();
		i.readInt32();
		e.dataSize = e.fileSize = i.readInt32();
		e.compressed = false;
	}
	public function read():List<Entry> {
		var all = new List(), e;
		while ((e = readEntryHeader()) != null) {
			if (e.crc32 == null) readUnsized(e);
			else e.data = i.read(e.dataSize);
			all.add(e);
		}
		return all;
	}
	public static function readZip(i:haxe.io.Input) return new Reader(i).read();
	public static function unzip(f:Entry) {
		if (!f.compressed) return f.data;
		var z = new Uncompress(-15), s = Bytes.alloc(f.fileSize), r = z.execute(f.data, 0, s, 0);
		z.close();
		if (!r.done || r.read != f.data.length || r.write != f.fileSize) throw "Invalid compressed data for " + f.fileName;
		f.compressed = false;
		f.dataSize = f.fileSize;
		return f.data = s;
	}
}
