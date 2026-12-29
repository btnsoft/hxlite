package haxe.io;

class Output {
	public var bigEndian(default, set):Bool;

	public function writeByte(c:Int):Void throw new haxe.exceptions.NotImplementedException();

	public function writeBytes(s:Bytes, pos:Int, len:Int):Int {
		if (pos < 0 || len < 0 || pos > s.length - len) throw Error.OutsideBounds;
		for (i in 0...len) writeByte(s.get(pos + i));
		return len;
	}
	public function flush() {}
	public function close() {}
	function set_bigEndian(b:Bool):Bool return bigEndian = b;

	public function write(s:Bytes):Void writeFullBytes(s, 0, s.length);
	public function writeFullBytes(s:Bytes, pos:Int, len:Int)
		while (len > 0) {
			var k = writeBytes(s, pos, len);
			pos += k;
			len -= k;
		}
	public function writeFloat(x:Float) writeInt32(FPHelper.floatToI32(x));
	public function writeDouble(x:Float) {
		var l = FPHelper.low(x), h = FPHelper.high(x);
		writeInt32(bigEndian ? h : l);
		writeInt32(bigEndian ? l : h);
	}
	public function writeInt8(x:Int) {
		if (x < -0x80 || x >= 0x80) throw Error.Overflow;
		writeByte(x & 0xFF);
	}
	public function writeInt16(x:Int) {
		if (x < -0x8000 || x >= 0x8000) throw Error.Overflow;
		writeUInt16(x & 0xFFFF);
	}
	public function writeUInt16(x:Int) {
		if (x < 0 || x >= 0x10000) throw Error.Overflow;
		writeByte(bigEndian ? x >> 8 : x & 0xFF);
		writeByte(bigEndian ? x & 0xFF : x >> 8);
	}
	public function writeInt24(x:Int) {
		if (x < -0x800000 || x >= 0x800000) throw Error.Overflow;
		writeUInt24(x & 0xFFFFFF);
	}
	public function writeUInt24(x:Int) {
		if (x < 0 || x >= 0x1000000) throw Error.Overflow;
		writeByte(bigEndian ? x >> 16 : x & 0xFF);
		writeByte((x >> 8) & 0xFF);
		writeByte(bigEndian ? x & 0xFF : x >> 16);
	}
	public function writeInt32(x:Int)
		for (i in 0...4) writeByte((x >>> (bigEndian ? 24 - i * 8 : i * 8)) & 0xFF);
	public function prepare(nbytes:Int) {}
	public function writeInput(i:Input, ?bufsize:Int) {
		var buf = Bytes.alloc(bufsize == null ? 4096 : bufsize);
		try {
			while (true) {
				var len = i.readBytes(buf, 0, buf.length);
				if (len == 0) throw Error.Blocked;
				writeFullBytes(buf, 0, len);
			}
		} catch (e:Eof) {}
	}
	public function writeString(s:String, ?encoding:Encoding) write(Bytes.ofString(s, encoding));
}
