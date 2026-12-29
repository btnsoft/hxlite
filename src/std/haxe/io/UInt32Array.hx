package haxe.io;

typedef UInt32ArrayData = ArrayBufferView.ArrayBufferViewData;

abstract UInt32Array(UInt32ArrayData) {
	public static inline var BYTES_PER_ELEMENT = 4;

	public var length(get, never):Int;
	public var view(get, never):ArrayBufferView;

	public inline function new(elements:Int) this = new ArrayBufferView(elements * BYTES_PER_ELEMENT).getData();

	inline function get_length() return this.byteLength >> 2;
	public inline function get_view():ArrayBufferView return ArrayBufferView.fromData(this);
	@:arrayAccess public inline function get(index:Int):UInt return this.bytes.getInt32((index << 2) + this.byteOffset);
	@:arrayAccess public inline function set(index:Int, value:UInt):UInt {
		if (index >= 0 && index < length) this.bytes.setInt32((index << 2) + this.byteOffset, value);
		return value;
	}
	public inline function sub(begin:Int, ?length:Int):UInt32Array return fromData(this.sub(begin << 2, length == null ? null : length << 2));
	public inline function subarray(?begin:Int, ?end:Int):UInt32Array return fromData(this.subarray(begin == null ? null : begin << 2, end == null ? null : end << 2));
	public inline function getData():UInt32ArrayData return this;
	public static function fromData(d:UInt32ArrayData):UInt32Array return cast d;
	public static function fromArray(a:Array<UInt>, pos:Int = 0, ?length:Int):UInt32Array {
		if (length == null) length = a.length - pos;
		if (pos < 0 || length < 0 || pos > a.length - length) throw Error.OutsideBounds;
		var r = new UInt32Array(a.length);
		for (i in 0...length) r[i] = a[i + pos];
		return r;
	}
	public static function fromBytes(bytes:Bytes, bytePos:Int = 0, ?length:Int):UInt32Array
		return fromData(ArrayBufferView.fromBytes(bytes, bytePos, (length == null ? (bytes.length - bytePos) >> 2 : length) << 2).getData());
}
