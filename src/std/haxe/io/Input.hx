package haxe.io;

class Input {
	public var bigEndian(default, set):Bool;

	public function readByte():Int throw new haxe.exceptions.NotImplementedException();

	public function readBytes(s:Bytes, pos:Int, len:Int):Int {
		if (pos < 0 || len < 0 || pos > s.length - len) throw Error.OutsideBounds;
		var k = len;
		try {
			while (k > 0) {
				s.set(pos, readByte());
				pos++;
				k--;
			}
		} catch (e:Eof) {}
		return len - k;
	}
	public function close():Void {}
	function set_bigEndian(b:Bool):Bool return bigEndian = b;

	public function readAll(?bufsize:Int):Bytes {
		var buf = Bytes.alloc(bufsize == null ? 1 << 14 : bufsize), total = new BytesBuffer();
		try {
			while (true) {
				var n = readBytes(buf, 0, buf.length);
				if (n == 0) throw Error.Blocked;
				total.addBytes(buf, 0, n);
			}
		} catch (e:Eof) {}
		return total.getBytes();
	}
	public function readFullBytes(s:Bytes, pos:Int, len:Int):Void
		while (len > 0) {
			var k = readBytes(s, pos, len);
			if (k == 0) throw Error.Blocked;
			pos += k;
			len -= k;
		}
	public function read(nbytes:Int):Bytes {
		var s = Bytes.alloc(nbytes);
		readFullBytes(s, 0, nbytes);
		return s;
	}
	public function readUntil(end:Int):String {
		var buf = new BytesBuffer(), c;
		while ((c = readByte()) != end) buf.addByte(c);
		return buf.getBytes().toString();
	}
	public function readLine():String {
		var buf = new BytesBuffer(), c, s;
		try {
			while ((c = readByte()) != 10) buf.addByte(c);
			s = buf.getBytes().toString();
			if (s.charCodeAt(s.length - 1) == 13) s = s.substr(0, -1);
		} catch (e:Eof) {
			s = buf.getBytes().toString();
			if (s.length == 0) throw e;
		}
		return s;
	}
	public function readFloat():Float return FPHelper.i32ToFloat(readInt32());
	public function readDouble():Float {
		var a = readInt32(), b = readInt32();
		return bigEndian ? FPHelper.i64ToDouble(b, a) : FPHelper.i64ToDouble(a, b);
	}
	public function readInt8():Int {
		var n = readByte();
		return n >= 128 ? n - 256 : n;
	}
	public function readUInt16():Int {
		var a = readByte(), b = readByte();
		return bigEndian ? b | (a << 8) : a | (b << 8);
	}
	public function readInt16():Int {
		var n = readUInt16();
		return n & 0x8000 != 0 ? n - 0x10000 : n;
	}
	public function readUInt24():Int {
		var a = readByte(), b = readByte(), c = readByte();
		return bigEndian ? c | (b << 8) | (a << 16) : a | (b << 8) | (c << 16);
	}
	public function readInt24():Int {
		var n = readUInt24();
		return n & 0x800000 != 0 ? n - 0x1000000 : n;
	}
	public function readInt32():Int {
		var a = readUInt16(), b = readUInt16();
		return bigEndian ? b | (a << 16) : a | (b << 16);
	}
	public function readString(len:Int, ?encoding:Encoding):String return read(len).getString(0, len, encoding);
}
