package haxe.crypto;

import haxe.io.Bytes;

class Sha1 {
	public static function encode(s:String):String return make(Bytes.ofString(s)).toHex();
	public static function make(b:Bytes):Bytes
		return Digest.run(b, [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0], true, block, 5);

	static function block(h:Array<Int>, w:Array<Int>) {
		for (i in 16...80) w[i] = Digest.rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
		var a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
		for (i in 0...80) {
			var f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
			var t = Digest.rol(a, 5) + f + e + w[i];
			e = d;
			d = c;
			c = Digest.rol(b, 30);
			b = a;
			a = t;
		}
		h[0] += a;
		h[1] += b;
		h[2] += c;
		h[3] += d;
		h[4] += e;
	}
}
