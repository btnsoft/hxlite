package haxe.zip;

import haxe.io.Bytes;

/* A canonical prefix code: how many codes there are of every length, and the symbols in code order. */
private class Code {
	final counts = [for (_ in 0...16) 0];
	final symbols:Array<Int> = [];

	public function new(lengths:Array<Int>) {
		for (n in 1...16) for (s in 0...lengths.length) if (lengths[s] == n) {
			counts[n]++;
			symbols.push(s);
		}
	}
	/* One bit at a time: the codes of one length are consecutive numbers. */
	public function read(bits:Int->Int):Int {
		var code = 0, first = 0, at = 0;
		for (n in 1...16) {
			code |= bits(1);
			var count = counts[n];
			if (code - first < count) return symbols[at + code - first];
			at += count;
			first = (first + count) << 1;
			code <<= 1;
		}
		throw "Invalid data";
	}
}

/* Reads a zlib stream, or a bare deflate stream without a header, as far as it is asked for. */
class InflateImpl {
	static final order = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
	static var fixedCodes:Code;
	static var fixedDistances:Code;

	final input:haxe.io.Input;
	final checksum:Null<haxe.crypto.Adler32>;
	var held = 0;
	var nheld = 0;
	/* everything decoded so far; matches look back into it */
	var out = Bytes.alloc(1024);
	var size = 0;
	var given = 0;
	var last = false;
	var done = false;
	var codes:Null<Code>;
	var distances:Code;
	var stored = 0;

	public function new(i:haxe.io.Input, ?header = true, ?crc = true) {
		input = i;
		checksum = crc ? new haxe.crypto.Adler32() : null;
		if (!header) return;
		var method = i.readByte(), flags = i.readByte();
		if (method & 15 != 8 || method >> 4 > 7) throw "Invalid data";
		if (((method << 8) + flags) % 31 != 0) throw "Invalid data";
		if (flags & 32 != 0) throw "Unsupported dictionary";
	}

	function bits(n:Int):Int {
		while (nheld < n) {
			held |= input.readByte() << nheld;
			nheld += 8;
		}
		var v = held & ((1 << n) - 1);
		held >>>= n;
		nheld -= n;
		return v;
	}
	function put(b:Int) {
		if (size == out.length) {
			/* the part that was handed out is dropped except for the window */
			var from = given < size - 32768 ? given : size - 32768;
			if (from < 0) from = 0;
			// Accumulate discarded bytes once. The rest stays in the sliding window.
			if (checksum != null && from > 0) checksum.update(out, 0, from);
			var more = Bytes.alloc((size - from) * 2 + 1024);
			more.blit(0, out, from, size - from);
			out = more;
			size -= from;
			given -= from;
		}
		out.set(size++, b);
	}

	function block() {
		if (last) {
			held = nheld = 0;
			if (checksum != null) {
				checksum.update(out, 0, size);
				if (!checksum.equals(haxe.crypto.Adler32.read(input))) throw "Invalid CRC";
			}
			done = true;
			return;
		}
		last = bits(1) == 1;
		switch (bits(2)) {
			case 0:
				held = nheld = 0;
				stored = input.readUInt16();
				if (stored != 0xFFFF - input.readUInt16()) throw "Invalid data";
			case 1:
				if (fixedCodes == null) {
					fixedCodes = new Code([for (i in 0...288) i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8]);
					fixedDistances = new Code([for (_ in 0...30) 5]);
				}
				codes = fixedCodes;
				distances = fixedDistances;
			case 2:
				var nc = bits(5) + 257, nd = bits(5) + 1, nl = bits(4) + 4, first = [for (_ in 0...19) 0];
				for (i in 0...nl) first[order[i]] = bits(3);
				var meta = new Code(first), lengths = [];
				while (lengths.length < nc + nd) switch (meta.read(bits)) {
					case 16:
						if (lengths.length == 0) throw "Invalid data";
						var same = lengths[lengths.length - 1];
						for (_ in 0...bits(2) + 3) lengths.push(same);
					case 17: for (_ in 0...bits(3) + 3) lengths.push(0);
					case 18: for (_ in 0...bits(7) + 11) lengths.push(0);
					case n: lengths.push(n);
				}
				if (lengths.length > nc + nd) throw "Invalid data";
				codes = new Code(lengths.slice(0, nc));
				distances = new Code(lengths.slice(nc));
			case _: throw "Invalid data";
		}
	}
	function step() {
		if (stored > 0) {
			stored--;
			put(input.readByte());
		} else if (codes == null) block();
		else switch (codes.read(bits)) {
			case 256: codes = null;
			case s if (s < 256): put(s);
			case s:
				if (s > 285) throw "Invalid data";
				var n = s < 265 ? s - 254 : s == 285 ? 258 : {
					var extra = (s - 261) >> 2;
					(((s - 261) & 3 | 4) << extra) + 3 + bits(extra);
				}
				var d = distances.read(bits);
				if (d > 29) throw "Invalid data";
				var back = d < 4 ? d + 1 : {
					var extra = (d >> 1) - 1;
					((d & 1 | 2) << extra) + 1 + bits(extra);
				}
				if (back > size) throw "Invalid data";
				for (_ in 0...n) put(out.get(size - back));
		}
	}

	/* Fewer bytes than asked for: the stream is over. */
	public function readBytes(b:Bytes, pos:Int, len:Int):Int {
		while (!done && size - given < len) step();
		var n = size - given < len ? size - given : len;
		b.blit(pos, out, given, n);
		given += n;
		return n;
	}
	/* The end marker and the checksum are taken from the input too. */
	@:allow(haxe.zip) function atEnd():Bool {
		while (!done && size == given) step();
		return done && size == given;
	}

	public static function run(i:haxe.io.Input, ?bufsize = 65536):Bytes {
		var z = new InflateImpl(i), all = new haxe.io.BytesBuffer(), part = Bytes.alloc(bufsize);
		while (true) {
			var n = z.readBytes(part, 0, bufsize);
			all.addBytes(part, 0, n);
			if (n < bufsize) return all.getBytes();
		}
	}
}
