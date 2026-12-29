package eval.integers;

private class Bits {
	public final v:haxe.Int64;
	public inline function new(v) this.v = v;
	public function toString():String {
		if (v.high >= 0) return haxe.Int64.toStr(v);
		var tenth = (v >>> 1) / 5;
		return haxe.Int64.toStr(tenth) + haxe.Int64.toStr(v - tenth * 10);
	}
}

/* The unsigned 64-bit integer of the interpreter. */
abstract UInt64(Bits) {
	public static final MAX:UInt64 = of(-1);
	public static final ZERO:UInt64 = of(0);
	public static final ONE:UInt64 = of(1);

	static inline function of(v:haxe.Int64):UInt64 return cast new Bits(v);
	static inline function bits(x:UInt64):haxe.Int64 return (cast x : Bits).v;

	public static function ofInt(i:Int):UInt64 return of(i);
	public static function max(a:UInt64, b:UInt64):UInt64 return compare(a, b) < 0 ? b : a;
	public static function min(a:UInt64, b:UInt64):UInt64 return compare(a, b) > 0 ? b : a;

	public function toInt():Int return this.v.low;
	public function toString():String return this.toString();
	public function successor():String return of(this.v + 1).toString();
	public function predecessor():String return of(this.v - 1).toString();

	function add(u:UInt64):UInt64 return of(this.v + bits(u));
	function sub(u:UInt64):UInt64 return of(this.v - bits(u));
	function mul(u:UInt64):UInt64 return of(this.v * bits(u));
	function logand(u:UInt64):UInt64 return of(this.v & bits(u));
	function logor(u:UInt64):UInt64 return of(this.v | bits(u));
	function logxor(u:UInt64):UInt64 return of(this.v ^ bits(u));
	function shift_left(i:Int):UInt64 return of(this.v << i);
	function lognot():UInt64 return of(~this.v);
	public static function ofString(s:String):UInt64 return of(parse(s, false));
	public static function compare(a:UInt64, b:UInt64):Int return haxe.Int64.ucompare(bits(a), bits(b));
	public function toInt64():Int64 return @:privateAccess Int64.of(this.v);

	function div(u:UInt64):UInt64 return of(quotient(this.v, bits(u)));
	public function remainder(u:UInt64):UInt64 return of(this.v - quotient(this.v, bits(u)) * bits(u));
	function shift_right(i:Int):UInt64 return of(this.v >>> i);

	static function quotient(a:haxe.Int64, b:haxe.Int64):haxe.Int64 {
		if (b == 0) throw "Division_by_zero";
		if (b.high < 0) return haxe.Int64.ucompare(a, b) < 0 ? 0 : 1;
		if (a.high >= 0) return a / b;
		/* halve, divide, double: the result is right or one too small */
		var q = ((a >>> 1) / b) << 1;
		return haxe.Int64.ucompare(a - q * b, b) < 0 ? q : q + 1;
	}

	/* An optional sign, then 0x, 0o, 0b or 0u in front of the digits, between which "_" may stand. Only
	 * decimal digits have to fit the sign: others fill the 64 bits. */
	static function parse(s:String, signed:Bool):haxe.Int64 {
		function bad():Dynamic throw 'The string is not a valid ${signed ? "Int64" : "UInt64"} representation';
		var at = 0, negative = false, base = 10, decimal = true;
		if (s.charAt(0) == "-" || s.charAt(0) == "+") {
			negative = s.charAt(at++) == "-";
			if (negative && !signed) bad();
		}
		if (s.charAt(at) == "0") {
			var known = true;
			switch s.charAt(at + 1).toLowerCase() {
				case "x": base = 16;
				case "o": base = 8;
				case "b": base = 2;
				case "u":
				case _: known = false;
			}
			if (known) {
				at += 2;
				decimal = false;
			}
		}
		var limit:haxe.Int64 = !decimal || !signed ? -1 : haxe.Int64.make(0x7FFFFFFF, 0xFFFFFFFF);
		if (decimal && negative) limit = haxe.Int64.make(0x80000000, 0);
		var most = quotient(limit, base), v:haxe.Int64 = 0;
		if (at >= s.length || s.charAt(at) == "_") bad();
		while (at < s.length) {
			var c = StringTools.fastCodeAt(s, at++);
			if (c == "_".code) continue;
			var digit = c >= "0".code && c <= "9".code ? c - "0".code : c >= "a".code && c <= "f".code ? c - "a".code + 10 : c >= "A".code && c <= "F".code ? c - "A".code + 10 : 99;
			if (digit >= base || haxe.Int64.ucompare(v, most) > 0) bad();
			v = v * base + digit;
			if (haxe.Int64.ucompare(v, digit) < 0 || haxe.Int64.ucompare(v, limit) > 0) bad();
		}
		return negative ? -v : v;
	}
	@:op(A + B) inline function _add(u:UInt64):UInt64 return add(u);
	@:op(A - B) inline function _sub(u:UInt64):UInt64 return sub(u);
	@:op(A * B) inline function _mul(u:UInt64):UInt64 return mul(u);
	@:op(A / B) inline function _div(u:UInt64):UInt64 return div(u);
	@:op(A % B) inline function _mod(u:UInt64):UInt64 return remainder(u);
	@:op(A & B) inline function _logand(u:UInt64):UInt64 return logand(u);
	@:op(A | B) inline function _logor(u:UInt64):UInt64 return logor(u);
	@:op(A ^ B) inline function _logxor(u:UInt64):UInt64 return logxor(u);
	@:op(A << B) inline function _shift_left(i:Int):UInt64 return shift_left(i);
	@:op(A >> B) inline function _shift_right(i:Int):UInt64 return shift_right(i);
	@:op(~A) inline function _lognot():UInt64 return lognot();
	@:op(A != B) static inline function ne(a:UInt64, b:UInt64):Bool return compare(a, b) != 0;
	@:op(A == B) static inline function eq(a:UInt64, b:UInt64):Bool return compare(a, b) == 0;
	@:op(A < B) static inline function lt(a:UInt64, b:UInt64):Bool return compare(a, b) < 0;
	@:op(A > B) static inline function gt(a:UInt64, b:UInt64):Bool return compare(a, b) > 0;
	@:op(A <= B) static inline function lte(a:UInt64, b:UInt64):Bool return compare(a, b) <= 0;
	@:op(A >= B) static inline function gte(a:UInt64, b:UInt64):Bool return compare(a, b) >= 0;
}
