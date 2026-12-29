import haxe.Int64; import haxe.Int32;
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e) + "/" + e.message);
static function l(...r:Dynamic):Array<Dynamic> return r.toArray();
static function s(x:Int64):String return Int64.toStr(x);
static function main() {
 var big = Int64.parseString("9223372036854775807"), min = Int64.parseString("-9223372036854775808"), v:Array<Int64> = [Int64.ofInt(0), Int64.ofInt(1), Int64.ofInt(-1), Int64.ofInt(7), Int64.ofInt(-1000003), Int64.make(1, 0), Int64.make(0, -1), Int64.make(0x12345678, 0x9ABCDEF0), big, min];
 for (a in v) for (b in v) t(s(a) + "," + s(b), () -> { var d = try { var r = Int64.divMod(a, b); s(r.quotient) + "r" + s(r.modulus); } catch (e) "E" + e.message; [s(a + b), s(a - b), s(a * b), d, s(a & b), s(a | b), s(a ^ b), "" + (a < b) + (a == b) + (a >= b), "" + Int64.compare(a, b), "" + Int64.ucompare(a, b)].join(" "); });
 for (a in v) t("sh " + s(a), () -> [for (n in [0, 1, 31, 32, 33, 63, 64, 65, -1]) s(a << n) + "/" + s(a >> n) + "/" + s(a >>> n)].join(" "));
 for (a in v) t("un " + s(a), () -> { var c = a; c++; ++c; c--; l(s(-a), s(~a), s(c), Int64.isNeg(a), Int64.isZero(a), a.high, a.low, try Int64.toInt(a) catch (e) e.message, s(Int64.neg(a))); });
 for (x in ["", "-", "12a", " 5", "+5", "9223372036854775808", "-9223372036854775809", "007", "- 1"]) t("p" + x, () -> s(Int64.parseString(x)));
 for (x in [1.5, -1.5, 1e15, 9007199254740991.0, 9007199254740993.0, Math.NaN, Math.POSITIVE_INFINITY, -9007199254740991.0]) t("f" + x, () -> s(Int64.fromFloat(x)));
 t("trace", () -> "" + big + [for (x in v) Int64.toStr(x)].length);
 t("i32", () -> { var a:Int32 = 0x7FFFFFFF, b:Int32 = -5; var c = a; c++; l(a + 1, a * a, a * b, b - a, -b, ~a, a << 1, b >>> 1, b >> 1, c, a > b, a / b, a % 7, a & b, a | b, a ^ b, Int32.ucompare(a, b), (a : Float), a + 0.5, a / 2); });
 t("uint", () -> { var a:UInt = 0xFFFFFFFF, b:UInt = 3; var f:Float = a; var c = a; c++; l(a, a / b, a % b, a > b, a * b, a - b, b - a, a >> 4, a >>> 4, a << 4, f, c, a == -1, a + 0.5, -a, ~b, "" + a, Std.string(a), a & b, a >= a, b < 5, b < -1); });
 t("uintf", () -> { var a:UInt = 0x80000000; l(a * 1.0, a / 2, a + 1, (a : Float) / 3, a % 7, Math.max(a, 1)); });
 t("i64h", () -> l(s(haxe.Int64Helper.parseString("42")), s(haxe.Int64Helper.fromFloat(42.9))));
 t("fp", () -> { var d = haxe.io.FPHelper.doubleToI64(1.5); l(haxe.io.FPHelper.floatToI32(1.5), haxe.io.FPHelper.i32ToFloat(0x40490FDB), d.high, d.low, haxe.io.FPHelper.i64ToDouble(0, 0x40000000), haxe.io.FPHelper.floatToI32(0), haxe.io.FPHelper.floatToI32(1e300), haxe.io.FPHelper.floatToI32(1e-45)); });
}}
