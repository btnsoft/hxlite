package haxe.ds;

private typedef VectorData<T> = eval.Vector<T>;

/* Fixed size array. */
abstract Vector<T>(Array<T>) {
	static function invalidBlit():Void;
	/* From here on the array neither grows nor shrinks: writing past the end does nothing. */
	static function fixed<T>(a:Array<T>):Array<T>;
	public var length(get, never):Int;

	extern overload public inline function new(length:Int) this = make(length);
	extern overload public inline function new(length:Int, defaultValue:T) this = fillNew(length, defaultValue);

	static function make<T>(n:Int):Array<T> {
		if (n < 0) throw "Vector size must be >= 0";
		var a:Array<T> = [];
		a.resize(n);
		return fixed(a);
	}
	static function fillNew<T>(n:Int, v:T):Array<T> {
		if (n < 0) throw "Vector size must be >= 0";
		return fixed([for (_ in 0...n) v]);
	}

	@:op([]) public inline function get(index:Int):T return this[index];
	@:op([]) public inline function set(index:Int, val:T):T return this[index] = val;
	inline function get_length():Int return this.length;
	public function fill(value:T):Void for (i in 0...this.length) this[i] = value;

	public static function blit<T>(src:Vector<T>, srcPos:Int, dest:Vector<T>, destPos:Int, len:Int):Void {
		if (src == null || dest == null || srcPos == null || destPos == null || len == null) throw "Null Access";
		/* Reject invalid ranges before touching either vector, even for overlapping copies. */
		if (len < 0 || srcPos < 0 || destPos < 0 || srcPos > src.length - len || destPos > dest.length - len) {
			invalidBlit();
			throw haxe.io.Error.OutsideBounds;
		}
		if (src == dest && srcPos < destPos) {
			var i = len;
			while (--i >= 0) dest[destPos + i] = src[srcPos + i];
		} else for (i in 0...len) dest[destPos + i] = src[srcPos + i];
	}
	public function toArray():Array<T> return this.copy();
	public inline function toData():VectorData<T> return cast this;
	static public inline function fromData<T>(data:VectorData<T>):Vector<T> return cast data;
	static public function fromArrayCopy<T>(array:Array<T>):Vector<T> return cast fixed(array.copy());
	public function copy<T>():Vector<T> return cast fixed(this.copy());
	public function join(sep:String):String return this.join(sep);
	public function map<S>(f:T->S):Vector<S> return cast fixed(this.map(f));
	public function sort(f:T->T->Int):Void {
		#if hxl_vector_sort
		ArraySort.sort(this, f);
		#else
		throw "not yet supported";
		#end
	}
}
