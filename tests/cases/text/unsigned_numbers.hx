class Main {
	static function main() {
		trace(-1u32);
		trace(-1u32 == (-1 : UInt));
		var d:Dynamic = -1u32;
		trace(d);
		var u:UInt = 0xFFFFFFFF;
		trace(u + 0.0);
		trace(u > 5u32);
		trace(Std.int(1e10));
		trace(Std.int(Math.NaN));
		trace(Math.floor(-1.5) + Math.ceil(1.2) + Math.round(2.5));
		trace(-5 % 3);
		trace(5i64 * 3i64);
	}
}
