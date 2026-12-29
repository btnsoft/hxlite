package haxe.crypto;

import haxe.io.Bytes;

class Md5 {
	static final turns = [[7, 12, 17, 22], [5, 9, 14, 20], [4, 11, 16, 23], [6, 10, 15, 21]];
	static final sines = [for (i in 0...64) {
		var v = Math.ffloor(Math.abs(Math.sin(i + 1)) * 4294967296.0), hi = Math.ffloor(v / 65536);
		(Std.int(hi) << 16) | Std.int(v - hi * 65536);
	}];

	public static function encode(s:String):String return make(Bytes.ofString(s)).toHex();
	public static function make(b:Bytes):Bytes
		return Digest.run(b, [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476], false, block, 4);

	static function block(h:Array<Int>, w:Array<Int>) {
		var a = h[0], b = h[1], c = h[2], d = h[3];
		for (i in 0...64) {
			var f, g;
			switch i >> 4 {
				case 0: f = (b & c) | (~b & d); g = i;
				case 1: f = (d & b) | (~d & c); g = (5 * i + 1) & 15;
				case 2: f = b ^ c ^ d; g = (3 * i + 5) & 15;
				case _: f = c ^ (b | ~d); g = (7 * i) & 15;
			}
			var t = d;
			d = c;
			c = b;
			b += Digest.rol(a + f + sines[i] + w[g], turns[i >> 4][i & 3]);
			a = t;
		}
		h[0] += a;
		h[1] += b;
		h[2] += c;
		h[3] += d;
	}
}
