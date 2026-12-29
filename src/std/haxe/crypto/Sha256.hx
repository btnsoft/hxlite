package haxe.crypto;

import haxe.io.Bytes;

class Sha256 {
	/* first 32 bits of the fractional part of a root of the first primes */
	static function constants(n:Int, root:Float):Array<Int> {
		var r = [], p = 2;
		while (r.length < n) {
			var prime = true;
			for (q in 2...p) if (q * q <= p && p % q == 0) prime = false;
			if (prime) {
				var x = Math.pow(p, root), f = (x - Math.ffloor(x)) * 65536, hi = Std.int(f);
				r.push((hi << 16) | Std.int((f - hi) * 65536));
			}
			p++;
		}
		return r;
	}
	static final K = constants(64, 1 / 3);
	static final H = constants(8, 1 / 2);

	public static function encode(s:String):String return make(Bytes.ofString(s)).toHex();
	public static function make(b:Bytes):Bytes return Digest.run(b, H.copy(), true, block, 8);

	@:allow(haxe.crypto.Sha224)
	static function block(h:Array<Int>, w:Array<Int>) {
		for (i in 16...64) {
			var x = w[i - 15], y = w[i - 2];
			w[i] = w[i - 16] + (Digest.ror(x, 7) ^ Digest.ror(x, 18) ^ (x >>> 3)) + w[i - 7] + (Digest.ror(y, 17) ^ Digest.ror(y, 19) ^ (y >>> 10));
		}
		var s = h.copy();
		for (i in 0...64) {
			var a = s[0], e = s[4];
			var t1 = s[7] + (Digest.ror(e, 6) ^ Digest.ror(e, 11) ^ Digest.ror(e, 25)) + ((e & s[5]) ^ (~e & s[6])) + K[i] + w[i];
			var t2 = (Digest.ror(a, 2) ^ Digest.ror(a, 13) ^ Digest.ror(a, 22)) + ((a & s[1]) ^ (a & s[2]) ^ (s[1] & s[2]));
			s.pop();
			s.unshift(t1 + t2);
			s[4] += t1;
		}
		for (i in 0...8) h[i] += s[i];
	}
}
