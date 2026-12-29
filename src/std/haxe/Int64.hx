package haxe;

private class ___Int64 {
	public var high:Int;
	public var low:Int;

	public inline function new(high, low) {
		this.high = high;
		this.low = low;
	}
	public function toString():String return Int64.toStr(cast this);
}
typedef __Int64 = ___Int64;

@:transitive
abstract Int64(___Int64) from ___Int64 to ___Int64 {
	public var high(get, never):Int;
	public var low(get, never):Int;

	private inline function new(x:___Int64) this = x;
	inline function get_high():Int return this.high;
	inline function get_low():Int return this.low;
	static inline function mk(h:Int, l:Int):Int64 return new Int64(new ___Int64(h, l));

	public inline function copy():Int64 return mk(high, low);
	public static inline function make(high:Int32, low:Int32):Int64 return mk(high, low);
	@:from public static inline function ofInt(x:Int):Int64 return mk(x >> 31, x);
	@:deprecated('haxe.Int64.is() is deprecated. Use haxe.Int64.isInt64() instead')
	public static inline function is(val:Dynamic):Bool return isInt64(val);
	public static inline function isInt64(val:Dynamic):Bool return Std.isOfType(val, ___Int64);
	@:deprecated("Use high instead")
	public static inline function getHigh(x:Int64):Int return x.high;
	@:deprecated("Use low instead")
	public static inline function getLow(x:Int64):Int return x.low;
	public static function toInt(x:Int64):Int {
		if (x.high != x.low >> 31) throw "Overflow";
		return x.low;
	}
	public static inline function isNeg(x:Int64):Bool return x.high < 0;
	public static inline function isZero(x:Int64):Bool return x == 0;
	public static function compare(a:Int64, b:Int64):Int
	{
		var x:Int = a.high, y:Int = b.high;
		return x == y ? Int32.ucompare(a.low, b.low) : (x < 0) == (y < 0) ? x - y : x < 0 ? -1 : 1;
	}
	public static function ucompare(a:Int64, b:Int64):Int {
		var v = Int32.ucompare(a.high, b.high);
		return v != 0 ? v : Int32.ucompare(a.low, b.low);
	}
	public static inline function toStr(x:Int64):String return x.toString();
	function toString():String {
		var i:Int64 = cast this;
		if (i == 0) return "0";
		var s = "", neg = i.high < 0;
		while (i != 0) {
			var r = divMod(i, 10);
			s = Std.string(r.modulus.low < 0 ? -r.modulus.low : r.modulus.low) + s;
			i = r.quotient;
		}
		return neg ? "-" + s : s;
	}
	public static inline function parseString(s:String):Int64 return Int64Helper.parseString(s);
	public static inline function fromFloat(f:Float):Int64 return Int64Helper.fromFloat(f);

	public static function divMod(dividend:Int64, divisor:Int64):{quotient:Int64, modulus:Int64} {
		if (divisor.high == 0) {
			if (divisor.low == 0) throw "divide by zero";
			if (divisor.low == 1) return {quotient: dividend.copy(), modulus: 0};
		}
		var neg = isNeg(dividend) != isNeg(divisor), modulus = isNeg(dividend) ? -dividend : dividend.copy();
		divisor = abs(divisor);
		var quotient:Int64 = 0, mask:Int64 = 1;
		while (!isNeg(divisor)) {
			var c = ucompare(divisor, modulus);
			divisor <<= 1;
			mask <<= 1;
			if (c >= 0) break;
		}
		while (mask != 0) {
			if (ucompare(modulus, divisor) >= 0) {
				quotient |= mask;
				modulus -= divisor;
			}
			mask >>>= 1;
			divisor >>>= 1;
		}
		if (neg) quotient = -quotient;
		if (isNeg(dividend)) modulus = -modulus;
		return {quotient: quotient, modulus: modulus};
	}
	static function abs(x:Int64):Int64 return x.high < 0 ? -x : x;

	@:op(-A) public static function neg(x:Int64):Int64 {
		var low = ~x.low + 1, high = ~x.high;
		if (low == 0) high++;
		return mk(high, low);
	}
	@:op(++A) private inline function preIncrement():Int64 { this = add(cast this, ofInt(1)); return cast this; }
	@:op(A++) private inline function postIncrement():Int64 { var r:Int64 = cast this; this = add(r, ofInt(1)); return r; }
	@:op(--A) private inline function preDecrement():Int64 { this = sub(cast this, ofInt(1)); return cast this; }
	@:op(A--) private inline function postDecrement():Int64 { var r:Int64 = cast this; this = sub(r, ofInt(1)); return r; }
	@:op(A + B) public static function add(a:Int64, b:Int64):Int64 {
		var high = a.high + b.high, low = a.low + b.low;
		if (Int32.ucompare(low, a.low) < 0) high++;
		return mk(high, low);
	}
	@:op(A + B) @:commutative private static inline function addInt(a:Int64, b:Int):Int64 return add(a, b);
	@:op(A - B) public static function sub(a:Int64, b:Int64):Int64 {
		var high = a.high - b.high, low = a.low - b.low;
		if (Int32.ucompare(a.low, b.low) < 0) high--;
		return mk(high, low);
	}
	@:op(A - B) private static inline function subInt(a:Int64, b:Int):Int64 return sub(a, b);
	@:op(A - B) private static inline function intSub(a:Int, b:Int64):Int64 return sub(a, b);
	@:op(A * B) public static function mul(a:Int64, b:Int64):Int64 {
		var al = a.low & 0xFFFF, ah = a.low >>> 16, bl = b.low & 0xFFFF, bh = b.low >>> 16;
		var p00 = al * bl, p10 = ah * bl, p01 = al * bh, p11 = ah * bh, low = p00;
		var high = p11 + (p01 >>> 16) + (p10 >>> 16);
		p01 <<= 16;
		low += p01;
		if (Int32.ucompare(low, p01) < 0) high++;
		p10 <<= 16;
		low += p10;
		if (Int32.ucompare(low, p10) < 0) high++;
		return mk(high + a.low * b.high + a.high * b.low, low);
	}
	@:op(A * B) @:commutative private static inline function mulInt(a:Int64, b:Int):Int64 return mul(a, b);
	@:op(A / B) public static inline function div(a:Int64, b:Int64):Int64 return divMod(a, b).quotient;
	@:op(A / B) private static inline function divInt(a:Int64, b:Int):Int64 return div(a, b);
	@:op(A / B) private static inline function intDiv(a:Int, b:Int64):Int64 return toInt(div(a, b));
	@:op(A % B) public static inline function mod(a:Int64, b:Int64):Int64 return divMod(a, b).modulus;
	@:op(A % B) private static inline function modInt(a:Int64, b:Int):Int64 return toInt(mod(a, b));
	@:op(A % B) private static inline function intMod(a:Int, b:Int64):Int64 return toInt(mod(a, b));
	@:op(A == B) public static inline function eq(a:Int64, b:Int64):Bool return a.high == b.high && a.low == b.low;
	@:op(A == B) @:commutative private static inline function eqInt(a:Int64, b:Int):Bool return eq(a, b);
	@:op(A != B) public static inline function neq(a:Int64, b:Int64):Bool return !eq(a, b);
	@:op(A != B) @:commutative private static inline function neqInt(a:Int64, b:Int):Bool return neq(a, b);
	@:op(A < B) private static inline function lt(a:Int64, b:Int64):Bool return compare(a, b) < 0;
	@:op(A < B) private static inline function ltInt(a:Int64, b:Int):Bool return lt(a, b);
	@:op(A < B) private static inline function intLt(a:Int, b:Int64):Bool return lt(a, b);
	@:op(A <= B) private static inline function lte(a:Int64, b:Int64):Bool return compare(a, b) <= 0;
	@:op(A <= B) private static inline function lteInt(a:Int64, b:Int):Bool return lte(a, b);
	@:op(A <= B) private static inline function intLte(a:Int, b:Int64):Bool return lte(a, b);
	@:op(A > B) private static inline function gt(a:Int64, b:Int64):Bool return compare(a, b) > 0;
	@:op(A > B) private static inline function gtInt(a:Int64, b:Int):Bool return gt(a, b);
	@:op(A > B) private static inline function intGt(a:Int, b:Int64):Bool return gt(a, b);
	@:op(A >= B) private static inline function gte(a:Int64, b:Int64):Bool return compare(a, b) >= 0;
	@:op(A >= B) private static inline function gteInt(a:Int64, b:Int):Bool return gte(a, b);
	@:op(A >= B) private static inline function intGte(a:Int, b:Int64):Bool return gte(a, b);
	@:op(~A) private static inline function complement(a:Int64):Int64 return mk(~a.high, ~a.low);
	@:op(A & B) public static inline function and(a:Int64, b:Int64):Int64 return mk(a.high & b.high, a.low & b.low);
	@:op(A | B) public static inline function or(a:Int64, b:Int64):Int64 return mk(a.high | b.high, a.low | b.low);
	@:op(A ^ B) public static inline function xor(a:Int64, b:Int64):Int64 return mk(a.high ^ b.high, a.low ^ b.low);
	@:op(A << B) public static function shl(a:Int64, b:Int):Int64 {
		b &= 63;
		return b == 0 ? a.copy() : b < 32 ? mk((a.high << b) | (a.low >>> (32 - b)), a.low << b) : mk(a.low << (b - 32), 0);
	}
	@:op(A >> B) public static function shr(a:Int64, b:Int):Int64 {
		b &= 63;
		return b == 0 ? a.copy() : b < 32 ? mk(a.high >> b, (a.high << (32 - b)) | (a.low >>> b)) : mk(a.high >> 31, a.high >> (b - 32));
	}
	@:op(A >>> B) public static function ushr(a:Int64, b:Int):Int64 {
		b &= 63;
		return b == 0 ? a.copy() : b < 32 ? mk(a.high >>> b, (a.high << (32 - b)) | (a.low >>> b)) : mk(0, a.high >>> (b - 32));
	}
}
