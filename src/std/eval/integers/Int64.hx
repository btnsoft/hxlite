package eval.integers;

private class Bits {
	public final v:haxe.Int64;
	public inline function new(v) this.v = v;
	public function toString():String return haxe.Int64.toStr(v);
}

/* The signed 64-bit integer of the interpreter. */
abstract Int64(Bits) {
	public static final MIN:Int64 = of(haxe.Int64.make(0x80000000, 0));
	public static final MAX:Int64 = of(haxe.Int64.make(0x7FFFFFFF, 0xFFFFFFFF));
	public static final ZERO:Int64 = of(0);
	public static final ONE:Int64 = of(1);

	static inline function of(v:haxe.Int64):Int64 return cast new Bits(v);
	static inline function bits(x:Int64):haxe.Int64 return (cast x : Bits).v;

	public static function ofInt(i:Int):Int64 return of(i);
	public static function max(a:Int64, b:Int64):Int64 return compare(a, b) < 0 ? b : a;
	public static function min(a:Int64, b:Int64):Int64 return compare(a, b) > 0 ? b : a;

	public function toInt():Int return this.v.low;
	public function toString():String return this.toString();
	public function successor():String return of(this.v + 1).toString();
	public function predecessor():String return of(this.v - 1).toString();

	function add(u:Int64):Int64 return of(this.v + bits(u));
	function sub(u:Int64):Int64 return of(this.v - bits(u));
	function mul(u:Int64):Int64 return of(this.v * bits(u));
	function logand(u:Int64):Int64 return of(this.v & bits(u));
	function logor(u:Int64):Int64 return of(this.v | bits(u));
	function logxor(u:Int64):Int64 return of(this.v ^ bits(u));
	function shift_left(i:Int):Int64 return of(this.v << i);
	function lognot():Int64 return of(~this.v);
	public static function ofString(s:String):Int64 return of(@:privateAccess UInt64.parse(s, true));
	@:from public static function ofHxInt64(hx:haxe.Int64):Int64 return of(hx);
	@:to public function toHxInt64():haxe.Int64 return this.v;
	public static function compare(a:Int64, b:Int64):Int return haxe.Int64.compare(bits(a), bits(b));
	public function toUInt64():UInt64 return @:privateAccess UInt64.of(this.v);

	function div(u:Int64):Int64 {
		if (bits(u) == 0) throw "Division_by_zero";
		/* the smallest value has no positive counterpart and stays as it is */
		return bits(u) == -1 ? of(-this.v) : of(this.v / bits(u));
	}
	public function remainder(u:Int64):Int64 {
		if (bits(u) == 0) throw "Division_by_zero";
		return bits(u) == -1 ? of(0) : of(this.v % bits(u));
	}
	function shift_right(i:Int):Int64 return of(this.v >> i);
	@:op(A + B) inline function _add(u:Int64):Int64 return add(u);
	@:op(A - B) inline function _sub(u:Int64):Int64 return sub(u);
	@:op(A * B) inline function _mul(u:Int64):Int64 return mul(u);
	@:op(A / B) inline function _div(u:Int64):Int64 return div(u);
	@:op(A % B) inline function _mod(u:Int64):Int64 return remainder(u);
	@:op(A & B) inline function _logand(u:Int64):Int64 return logand(u);
	@:op(A | B) inline function _logor(u:Int64):Int64 return logor(u);
	@:op(A ^ B) inline function _logxor(u:Int64):Int64 return logxor(u);
	@:op(A << B) inline function _shift_left(i:Int):Int64 return shift_left(i);
	@:op(A >> B) inline function _shift_right(i:Int):Int64 return shift_right(i);
	@:op(~A) inline function _lognot():Int64 return lognot();
	@:op(A != B) static inline function ne(a:Int64, b:Int64):Bool return compare(a, b) != 0;
	@:op(A == B) static inline function eq(a:Int64, b:Int64):Bool return compare(a, b) == 0;
	@:op(A < B) static inline function lt(a:Int64, b:Int64):Bool return compare(a, b) < 0;
	@:op(A > B) static inline function gt(a:Int64, b:Int64):Bool return compare(a, b) > 0;
	@:op(A <= B) static inline function lte(a:Int64, b:Int64):Bool return compare(a, b) <= 0;
	@:op(A >= B) static inline function gte(a:Int64, b:Int64):Bool return compare(a, b) >= 0;
}
