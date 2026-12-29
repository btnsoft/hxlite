package haxe.io;

typedef UInt16ArrayData = ArrayBufferView.ArrayBufferViewData;

abstract UInt16Array(UInt16ArrayData) {
	public static inline var BYTES_PER_ELEMENT = 2;

	public var length(get, never):Int;
	public var view(get, never):ArrayBufferView;

	public inline function new(elements:Int) this = new ArrayBufferView(elements * BYTES_PER_ELEMENT).getData();

	inline function get_length() return this.byteLength >> 1;
	public inline function get_view():ArrayBufferView return ArrayBufferView.fromData(this);
	@:arrayAccess public inline function get(index:Int):Int return this.bytes.getUInt16((index << 1) + this.byteOffset);
	@:arrayAccess public inline function set(index:Int, value:Int):Int {
		if (index >= 0 && index < length) this.bytes.setUInt16((index << 1) + this.byteOffset, value);
		return value;
	}
	public inline function sub(begin:Int, ?length:Int):UInt16Array return fromData(this.sub(begin << 1, length == null ? null : length << 1));
	public inline function subarray(?begin:Int, ?end:Int):UInt16Array return fromData(this.subarray(begin == null ? null : begin << 1, end == null ? null : end << 1));
	public inline function getData():UInt16ArrayData return this;
	public static function fromData(d:UInt16ArrayData):UInt16Array return cast d;
	public static function fromArray(a:Array<Int>, pos:Int = 0, ?length:Int):UInt16Array {
		if (length == null) length = a.length - pos;
		if (pos < 0 || length < 0 || pos > a.length - length) throw Error.OutsideBounds;
		var r = new UInt16Array(a.length);
		for (i in 0...length) r[i] = a[i + pos];
		return r;
	}
	public static function fromBytes(bytes:Bytes, bytePos:Int = 0, ?length:Int):UInt16Array
		return fromData(ArrayBufferView.fromBytes(bytes, bytePos, (length == null ? (bytes.length - bytePos) >> 1 : length) << 1).getData());
}
