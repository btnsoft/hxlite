package haxe.zip;

import haxe.io.Bytes;
import haxe.io.BytesBuffer;

/* Deflate with the fixed codes and matches found through a table of three byte prefixes. The result is a
 * valid stream, though not byte for byte what the zlib library would choose. */
class Compress {
	final level:Int;
	var mode = FlushMode.NO;
	var all = new BytesBuffer();
	var ready:Null<Bytes>;
	var sent = 0;

	public function new(level:Int):Void this.level = level;
	/* The input is collected; the stream comes out once the flush mode is FINISH. Haxe misspells the
	 * field in the type alone, the object has "write". */
	public function execute(src:Bytes, srcPos:Int, dst:Bytes, dstPos:Int):{done:Bool, read:Int, wriet:Int} {
		var n = src.length - srcPos;
		if (ready == null) all.addBytes(src, srcPos, n);
		else n = 0;
		if (mode != FINISH) return cast {done: false, read: n, write: 0};
		if (ready == null) ready = run(all.getBytes(), level);
		var k = ready.length - sent;
		if (k > dst.length - dstPos) k = dst.length - dstPos;
		dst.blit(dstPos, ready, sent, k);
		sent += k;
		return cast {done: sent == ready.length, read: n, write: k};
	}
	public function setFlushMode(f:FlushMode):Void mode = f;
	public function close():Void {
		all = new BytesBuffer();
		ready = null;
		sent = 0;
	}

	public static function run(s:Bytes, level:Int):Bytes {
		var out = new BytesBuffer();
		out.addByte(0x78);
		out.addByte(level < 0 || level == 6 ? 0x9C : level < 2 ? 0x01 : level < 6 ? 0x5E : 0xDA);
		if (level == 0) plain(s, out);
		else new Packer(out).pack(s, level < 0 ? 32 : level * 8);
		var sum = haxe.crypto.Adler32.make(s);
		for (i in 0...4) out.addByte((sum >>> (24 - 8 * i)) & 255);
		return out.getBytes();
	}
	static function plain(s:Bytes, out:BytesBuffer) {
		var at = 0;
		do {
			var n = s.length - at < 0xFFFF ? s.length - at : 0xFFFF;
			out.addByte(at + n == s.length ? 1 : 0);
			for (v in [n, 0xFFFF - n]) {
				out.addByte(v & 255);
				out.addByte(v >> 8);
			}
			out.addBytes(s, at, n);
			at += n;
		} while (at < s.length);
	}
}

private class Packer {
	final out:BytesBuffer;
	var held = 0;
	var nheld = 0;

	public function new(out:BytesBuffer) this.out = out;
	function bits(v:Int, n:Int) {
		held |= v << nheld;
		nheld += n;
		while (nheld >= 8) {
			out.addByte(held & 255);
			held >>>= 8;
			nheld -= 8;
		}
	}
	/* codes go out with their highest bit first */
	function code(v:Int, n:Int) {
		var r = 0;
		for (i in 0...n) if (v >> i & 1 == 1) r |= 1 << (n - 1 - i);
		bits(r, n);
	}
	function symbol(s:Int) {
		if (s < 144) code(0x30 + s, 8);
		else if (s < 256) code(0x190 + s - 144, 9);
		else if (s < 280) code(s - 256, 7);
		else code(0xC0 + s - 280, 8);
	}
	function match(len:Int, dist:Int) {
		if (len == 258) symbol(285);
		else if (len < 11) symbol(254 + len);
		else {
			var v = len - 3, extra = 1;
			while (v >> extra >= 8) extra++;
			symbol(261 + extra * 4 + (v >> extra & 3));
			bits(v & ((1 << extra) - 1), extra);
		}
		var v = dist - 1;
		if (v < 4) code(v, 5);
		else {
			var extra = 1;
			while (v >> extra >= 4) extra++;
			code(2 * extra + 2 + (v >> extra & 1), 5);
			bits(v & ((1 << extra) - 1), extra);
		}
	}
	public function pack(s:Bytes, tries:Int) {
		var newest = new Map<Int, Int>(), before = [], at = 0;
		function note(i:Int) if (i + 2 < s.length) {
			var key = s.get(i) | s.get(i + 1) << 8 | s.get(i + 2) << 16, old = newest.get(key);
			before[i] = old == null ? -1 : old;
			newest.set(key, i);
		}
		bits(3, 3);
		while (at < s.length) {
			note(at);
			var best = 0, dist = 0, from = at + 2 < s.length ? before[at] : -1, left = tries;
			var most = s.length - at < 258 ? s.length - at : 258;
			while (from >= 0 && at - from <= 32768 && left-- > 0) {
				var n = 0;
				while (n < most && s.get(from + n) == s.get(at + n)) n++;
				if (n > best) {
					best = n;
					dist = at - from;
				}
				from = before[from];
			}
			if (best < 3) symbol(s.get(at++));
			else {
				match(best, dist);
				for (i in 1...best) note(at + i);
				at += best;
			}
		}
		symbol(256);
		if (nheld > 0) bits(0, 8 - nheld);
	}
}
