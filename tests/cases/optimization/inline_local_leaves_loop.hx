class Main {
	static function main() {
		for (i in 0...5) {
			inline function step(n:Int) { if (i == n) break; trace("s" + i); }
			step(3); trace(i);
		}
		for (i in 0...5) {
			inline function skip() { if (i % 2 == 0) continue; }
			skip(); trace("odd " + i);
		}
		var k = 0, n3 = Std.parseInt("3");
		while (true) {
			inline function both(a:Bool) { if (a) { k++; continue; } if (k > 3) break; }
			for (j in 0...n3) { both(k < 2); trace(k, j); }
			k++;
			both(false);
		}
		trace("end", k);
		for (i in 0...4) {
			inline function nested() { for (j in 0...3) { if (j == 1) break; trace(i, j); } if (i == 2) break; }
			nested(); trace("after", i);
		}
		for (i in 0...3) {
			inline function val():Int { if (i == 1) break; return i * 2; }
			trace(val());
		}
	}
}
