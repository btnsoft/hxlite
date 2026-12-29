import haxe.Int64;
class Main { static function t(f:()->Any) Sys.println(try Std.string(f()) catch (e) "! " + e.message);
static function main() { var a:Int64 = null, b = Int64.ofInt(1), n:Null<Int> = null;
 t(() -> a == b); t(() -> b == a); t(() -> a != b); t(() -> a == null); t(() -> b == null); t(() -> a < b); t(() -> Int64.toStr(a + b)); t(() -> Int64.toStr(a * b)); t(() -> Int64.compare(a, b)); t(() -> Int64.isZero(a)); t(() -> Int64.toInt(a)); t(() -> Int64.eq(null, b)); t(() -> a == 1); t(() -> Int64.toStr(-a)); t(() -> Int64.toStr(a >> 1)); t(() -> Int64.toStr(b << n)); t(() -> Int64.make(-1, n).high); t(() -> Int64.make(-1, n) == b);
 for (x in [1.1, 0.3, 7.77, 1 / 3, 123.456, -2.7]) t(() -> [DateTools.seconds(x), DateTools.minutes(x), DateTools.hours(x), DateTools.days(x), DateTools.make({ms: x, seconds: 3, minutes: 5, hours: 7, days: 11})]);
 var y = haxe.io.Bytes.alloc(4); t(() -> { y.setDouble(0, 1.1); 0; }); t(() -> y.toHex()); t(() -> { y.setInt64(0, b); 0; }); t(() -> y.toHex()); t(() -> y.getInt32(1)); t(() -> { y.setInt32(-1, 1); 0; }); t(() -> { y.setInt32(0, -2); y.getInt32(0); }); t(() -> { y.setUInt16(1, 0x12345); y.getUInt16(1); }); t(() -> y.sub(2147483647, 1)); t(() -> y.getInt32(2147483647)); t(() -> y.toHex());
}}
