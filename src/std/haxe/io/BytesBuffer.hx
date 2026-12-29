package haxe.io;

class BytesBuffer {
	public var length(get, never):Int;
	var data:Bytes;
	var used = 0;

	public function new() data = Bytes.alloc(16);

	function get_length():Int return used;

	/* Reserve storage without advancing the visible length until the write succeeds. */
	function room(n:Int):Int {
		if (n < 0 || n > 0x7FFFFFFF - used) throw Error.OutsideBounds;
		var end = used + n;
		if (end > data.length) {
			var size = data.length <= 0x3FFFFFFF ? data.length * 2 : end;
			if (size < end) size = end;
			var d = Bytes.alloc(size);
			d.blit(0, data, 0, used);
			data = d;
		}
		return end;
	}
	public function addByte(byte:Int):Void {
		var end = room(1);
		data.set(used, byte);
		used = end;
	}
	public function add(src:Bytes):Void {
		RawBytes.checkBytes(src);
		var end = room(src.length);
		data.blit(used, src, 0, src.length);
		used = end;
	}
	public function addString(v:String, ?encoding:Encoding):Void add(Bytes.ofString(v, encoding));
	public function addInt32(v:Int):Void {
		v = RawBytes.asInt(v);
		var end = room(4);
		data.setInt32(used, v);
		used = end;
	}
	public function addInt64(v:haxe.Int64):Void {
		RawBytes.checkInstance(v);
		var hi = RawBytes.asInt(v.high), lo = RawBytes.asInt(v.low);
		var end = room(8);
		data.setInt32(used, lo);
		data.setInt32(used + 4, hi);
		used = end;
	}
	public function addFloat(v:Float):Void addInt32(FPHelper.floatToI32(RawBytes.asNumber(v)));
	public function addDouble(v:Float):Void {
		v = RawBytes.asNumber(v);
		var end = room(8);
		data.setDouble(used, v);
		used = end;
	}
	public function addBytes(src:Bytes, pos:Int, len:Int):Void {
		RawBytes.checkBytes(src);
		pos = RawBytes.asIndex(pos);
		len = RawBytes.asIndex(len);
		if (pos < 0 || len < 0 || pos > src.length - len) throw Error.OutsideBounds;
		var end = room(len);
		data.blit(used, src, pos, len);
		used = end;
	}
	public function getBytes():Bytes return data.sub(0, used);
}
