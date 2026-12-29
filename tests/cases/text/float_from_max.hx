class Main {
	static function main() {
		var f:Float = Math.max(1e3, 2147483647);
		trace(f + 1, f - (-1.0), Math.min(2147483647, 1e10) + 1, Math.max(3, 2147483647) + 1);
		var u:UInt = 3, n:Null<Int> = null;
		trace(u > n, u < n, u >= n, (-1 : UInt) > u, u > (-1 : UInt), u >= u);
	}
}
