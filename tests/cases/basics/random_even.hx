/* Std.random has to be even for limits that do not divide 2^32, Math.random finer than 32 bits. */
class Main {
	static function share(limit:Int, below:Int):Bool {
		final rounds = 100000;
		var hits = 0;
		for (_ in 0...rounds) {
			final n = Std.random(limit);
			if (n < 0 || n >= limit)
				throw 'out of range: $n';
			if (n < below)
				hits++;
		}
		return Math.abs(hits / rounds - below / limit) < 0.02;
	}

	static function main() {
		Sys.println([share(0x60000000, 0x20000000), share(0x7FFFFFFF, 0x40000000), share(0x40000001, 0x20000000), share(3, 1)]);
		Sys.println([for (limit in [-1, 0, 1]) Std.random(limit)]);
		var fine = 0, low = 0;
		for (_ in 0...1000) {
			final x = Math.random();
			if (x < 0 || x >= 1)
				throw 'out of range: $x';
			final scaled = x * 4294967296.0;
			if (scaled != Math.ffloor(scaled))
				fine++;
			if (x < 0.5)
				low++;
		}
		Sys.println([fine > 900, low > 350 && low < 650]);
	}
}
