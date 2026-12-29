import eval.integers.Int64;
import eval.integers.UInt64;
class Main {
	static function t(f:Void->Dynamic):String return try Std.string(f()) catch (e:haxe.Exception) "ERR " + e.message;
	static function main() {
		var us = ["0", "1", "2", "10", "4294967295", "4294967296", "9223372036854775807", "9223372036854775808", "18446744073709551615", "12345678901234567890"];
		var u = [for (s in us) UInt64.ofString(s)];
		for (a in u) {
			Sys.println(a.toString() + " int " + a.toInt() + " i64 " + a.toInt64().toString() + " succ " + a.successor() + " pred " + a.predecessor() + " not " + (~a).toString() + " << " + (a << 3).toString() + " >> " + (a >> 3).toString());
			for (b in u) Sys.println("  " + [a + b, a - b, a * b, a & b, a | b, a ^ b].map(x -> x.toString()).join(" ") + " / " + t(() -> (a / b).toString()) + " % " + t(() -> (a % b).toString()) + " " + [a < b, a > b, a <= b, a >= b, a == b, a != b].join(" ") + " " + UInt64.max(a, b).toString() + " " + UInt64.min(a, b).toString() + " " + sign(UInt64.compare(a, b)));
		}
		var is = ["0", "1", "-1", "7", "-7", "4294967296", "-4294967297", "9223372036854775807", "-9223372036854775808"];
		var i = [for (s in is) Int64.ofString(s)];
		for (a in i) {
			Sys.println(a.toString() + " int " + a.toInt() + " u64 " + a.toUInt64().toString() + " succ " + a.successor() + " pred " + a.predecessor() + " not " + (~a).toString() + " << " + (a << 3).toString() + " >> " + (a >> 3).toString() + " hx " + haxe.Int64.toStr(a.toHxInt64()));
			for (b in i) Sys.println("  " + [a + b, a - b, a * b, a & b, a | b, a ^ b].map(x -> x.toString()).join(" ") + " / " + t(() -> (a / b).toString()) + " % " + t(() -> (a % b).toString()) + " " + [a < b, a > b, a <= b, a >= b, a == b, a != b].join(" ") + " " + Int64.max(a, b).toString() + " " + Int64.min(a, b).toString() + " " + sign(Int64.compare(a, b)));
		}
		Sys.println([UInt64.MAX, UInt64.ZERO, UInt64.ONE].map(x -> x.toString()).join(" ") + " " + [Int64.MAX, Int64.MIN, Int64.ZERO, Int64.ONE].map(x -> x.toString()).join(" "));
		Sys.println(UInt64.ofInt(5).toString() + " " + UInt64.ofInt(-1).toString() + " " + Int64.ofInt(-1).toString());
		for (s in ["", "x", "-1", "+5", "18446744073709551616", "0x1F", "0xFFFFFFFFFFFFFFFF", "1_000", " 1", "0b11", "0o17", "0u12", "9223372036854775808", "-9223372036854775809"]) Sys.println("'" + s + "' " + t(() -> UInt64.ofString(s).toString()) + " | " + t(() -> Int64.ofString(s).toString()));
		var h:Int64 = haxe.Int64.make(1, 2); var back:haxe.Int64 = h; Sys.println(h.toString() + " " + back);
		var a = eval.luv.Time.hrTime(), b = eval.luv.Time.hrTime(); Sys.println(b >= a);
		Sys.println(Std.string(UInt64.ofInt(5)) + " " + Std.string(Int64.ofInt(-5)));
	}
	static function sign(i:Int) return i < 0 ? -1 : i > 0 ? 1 : 0;
}
