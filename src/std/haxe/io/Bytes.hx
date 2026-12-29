package haxe.io;

class Bytes {
	public var length(default, null):Int;
	var b:RawBytes;

	function new(length:Int, b:BytesData) {
		this.b = RawBytes.part(b, length);
		/* asked last, so that no working register goes on naming a large block after its object is gone */
		this.length = RawBytes.size(this.b);
	}

	/* Single byte access outside the block reads null and writes nothing. */
	public function get(pos:Int):Int return RawBytes.get(b, pos);
	public function set(pos:Int, v:Int):Void RawBytes.set(b, pos, v);
	static inline function missing<T>(v:Null<T>):Bool return v == null;
	inline function check(pos:Int, n:Int) if (pos < 0 || pos > length - n) throw Error.OutsideBounds;
	public function blit(pos:Int, src:Bytes, srcpos:Int, len:Int):Void if (!RawBytes.blit(b, pos, src.b, srcpos, len)) throw Error.OutsideBounds;
	public function fill(pos:Int, len:Int, value:Int):Void if (!RawBytes.fill(b, pos, len, value)) throw Error.OutsideBounds;
	public function sub(pos:Int, len:Int):Bytes {
		if (missing(pos) || missing(len)) throw "Null Access";
		if (pos < 0 || len < 0 || pos > length - len) throw Error.OutsideBounds;
		var r = alloc(len);
		r.blit(0, this, pos, len);
		return r;
	}
	public function compare(other:Bytes):Int return RawBytes.compare(b, other.b);

	function load(pos:Int, n:Int):Int {
		var v = RawBytes.read(b, pos, n);
		if (v == null) throw Error.OutsideBounds;
		return v;
	}
	function store(pos:Int, n:Int, v:Int):Void if (!RawBytes.write(b, pos, n, v)) throw Error.OutsideBounds;
	public function getUInt16(pos:Int):Int return load(pos, 2);
	public function setUInt16(pos:Int, v:Int):Void store(pos, 2, v);
	public function getInt32(pos:Int):Int return load(pos, 4);
	public function setInt32(pos:Int, v:Int):Void store(pos, 4, v);
	public function getInt64(pos:Int):haxe.Int64 {
		if (missing(pos)) throw "Null Access";
		check(pos, 8);
		return haxe.Int64.make(getInt32(pos + 4), getInt32(pos));
	}
	public function setInt64(pos:Int, v:haxe.Int64):Void {
		if (missing(pos) || missing(v)) throw "Null Access";
		setInt32(pos, v.low);
		setInt32(pos + 4, v.high);
	}
	public function getFloat(pos:Int):Float return FPHelper.i32ToFloat(getInt32(pos));
	public function setFloat(pos:Int, v:Float):Void {
		if (missing(pos) || missing(v)) throw "Null Access";
		setInt32(pos, FPHelper.floatToI32(v));
	}
	public function getDouble(pos:Int):Float {
		if (missing(pos)) throw Error.OutsideBounds;
		check(pos, 8);
		return FPHelper.i64ToDouble(getInt32(pos), getInt32(pos + 4));
	}
	public function setDouble(pos:Int, v:Float):Void {
		if (missing(pos) || missing(v)) throw Error.OutsideBounds;
		setInt32(pos, FPHelper.low(v));
		setInt32(pos + 4, FPHelper.high(v));
	}

	public function getString(pos:Int, len:Int, ?encoding:Encoding):String {
		var s = RawBytes.string(b, pos, len);
		if (s == null) throw Error.OutsideBounds;
		return s;
	}
	public function toString():String {
		if (!RawBytes.valid(b)) throw "Invalid string";
		return getString(0, length);
	}

	public function toHex():String {
		var digits = "0123456789abcdef", s = new StringBuf();
		for (i in 0...length) {
			var c = RawBytes.get(b, i);
			s.add(digits.charAt(c >> 4));
			s.add(digits.charAt(c & 15));
		}
		return s.toString();
	}
	public inline function getData():BytesData return this;

	public static function alloc(length:Int):Bytes {
		length = RawBytes.asInt(length);
		return new Bytes(length, cast RawBytes.alloc(length));
	}

	public static function ofString(s:String, ?encoding:Encoding):Bytes {
		var d = RawBytes.ofString(s);
		return new Bytes(RawBytes.size(d), cast d);
	}
	public static function ofData(b:BytesData):Bytes return b;
	@:noCompletion public static function ofRaw(b:RawBytes):Bytes return new Bytes(RawBytes.size(b), cast b);
	@:noCompletion public inline function raw():RawBytes return b;

	public static function ofHex(s:String):Bytes {
		if (s == null) throw "Null Access";
		/* Eval consumes pairs of UTF-8 bytes, including for non-ASCII input. */
		var bytes = ofString(s);
		if ((bytes.length & 1) != 0) throw "Not a hex string (odd number of digits)";
		inline function digit(i:Int):Int {
			var c = bytes.get(i);
			return (c & 0xF) + ((c & 0x40) >> 6) * 9;
		}
		var r = alloc(bytes.length >> 1);
		for (i in 0...r.length) r.set(i, ((digit(i * 2) << 4) | digit(i * 2 + 1)) & 0xFF);
		return r;
	}
	public static inline function fastGet(b:BytesData, pos:Int):Int return b.get(pos);
}
