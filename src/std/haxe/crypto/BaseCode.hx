package haxe.crypto;

import haxe.io.Bytes;

/* Positional encoding with a power of two alphabet. */
class BaseCode {
	final base:Bytes;
	final nbits:Int;
	var values:Array<Int>;

	public function new(base:Bytes) {
		var n = 1;
		while (base.length > 1 << n) n++;
		if (n > 8 || base.length != 1 << n) throw "BaseCode : base length must be a power of two.";
		this.base = base;
		nbits = n;
	}

	public function encodeBytes(b:Bytes):Bytes {
		var bits = b.length * 8, size = Std.int((bits + nbits - 1) / nbits), out = Bytes.alloc(size);
		var acc = 0, have = 0, at = 0, mask = (1 << nbits) - 1;
		for (i in 0...b.length) {
			acc = ((acc << 8) | b.get(i)) & 0xFFFFFF;
			have += 8;
			while (have >= nbits) {
				have -= nbits;
				out.set(at++, base.get((acc >> have) & mask));
			}
		}
		if (have > 0) out.set(at, base.get((acc << (nbits - have)) & mask));
		return out;
	}

	public function decodeBytes(b:Bytes):Bytes {
		if (values == null) {
			values = [for (_ in 0...256) -1];
			for (i in 0...base.length) values[base.get(i)] = i;
		}
		var out = Bytes.alloc((b.length * nbits) >> 3), acc = 0, have = 0, at = 0;
		for (i in 0...b.length) {
			if (at == out.length) break;
			var v = values[b.get(i)];
			if (v == -1) throw "BaseCode : invalid encoded char";
			acc = ((acc << nbits) | v) & 0xFFFFFF;
			have += nbits;
			if (have >= 8) {
				have -= 8;
				out.set(at++, (acc >> have) & 0xFF);
			}
		}
		return out;
	}

	public function encodeString(s:String) return encodeBytes(Bytes.ofString(s)).toString();
	public function decodeString(s:String) return decodeBytes(Bytes.ofString(s)).toString();
	public static function encode(s:String, base:String) return new BaseCode(Bytes.ofString(base)).encodeString(s);
	public static function decode(s:String, base:String) return new BaseCode(Bytes.ofString(base)).decodeString(s);
}
