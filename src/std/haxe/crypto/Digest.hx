package haxe.crypto;

import haxe.io.Bytes;

/* Padding and block walking shared by the 64 byte block hashes. */
class Digest {
	public static function run(b:Bytes, state:Array<Int>, bigEndian:Bool, block:(Array<Int>, Array<Int>) -> Void, words:Int):Bytes {
		var total = ((b.length + 8) >> 6) * 64 + 64, m = Bytes.alloc(total);
		m.blit(0, b, 0, b.length);
		m.set(b.length, 0x80);
		var hi = b.length >>> 29, lo = b.length << 3;
		put(m, total - 8, bigEndian ? hi : lo, bigEndian);
		put(m, total - 4, bigEndian ? lo : hi, bigEndian);
		var at = 0;
		while (at < total) {
			block(state, [for (i in 0...16) take(m, at + i * 4, bigEndian)]);
			at += 64;
		}
		var out = Bytes.alloc(words * 4);
		for (i in 0...words) put(out, i * 4, state[i], bigEndian);
		return out;
	}
	static function put(b:Bytes, at:Int, v:Int, big:Bool)
		for (i in 0...4) b.set(at + i, (v >>> (big ? 24 - 8 * i : 8 * i)) & 0xFF);
	static function take(b:Bytes, at:Int, big:Bool):Int {
		var v = 0;
		for (i in 0...4) v |= b.get(at + i) << (big ? 24 - 8 * i : 8 * i);
		return v;
	}
	public static inline function rol(x:Int, n:Int) return (x << n) | (x >>> (32 - n));
	public static inline function ror(x:Int, n:Int) return (x >>> n) | (x << (32 - n));
}
