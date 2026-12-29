package haxe.io;

typedef UInt8ArrayData = ArrayBufferView.ArrayBufferViewData;

abstract UInt8Array(UInt8ArrayData) {
	public static inline var BYTES_PER_ELEMENT = 1;

	public var length(get, never):Int;
	public var view(get, never):ArrayBufferView;

	public inline function new(elements:Int) this = new ArrayBufferView(elements * BYTES_PER_ELEMENT).getData();

	inline function get_length() return this.byteLength;
	public inline function get_view():ArrayBufferView return ArrayBufferView.fromData(this);
	@:arrayAccess public inline function get(index:Int):Int return this.bytes.get(index + this.byteOffset);
	@:arrayAccess public inline function set(index:Int, value:Int):Int {
		if (index >= 0 && index < length) this.bytes.set(index + this.byteOffset, value);
		return value;
	}
	public inline function sub(begin:Int, ?length:Int):UInt8Array return fromData(this.sub(begin, length));
	public inline function subarray(?begin:Int, ?end:Int):UInt8Array return fromData(this.subarray(begin, end));
	public inline function getData():UInt8ArrayData return this;
	public static function fromData(d:UInt8ArrayData):UInt8Array return cast d;
	public static function fromArray(a:Array<Int>, pos:Int = 0, ?length:Int):UInt8Array {
		if (length == null) length = a.length - pos;
		if (pos < 0 || length < 0 || pos > a.length - length) throw Error.OutsideBounds;
		var r = new UInt8Array(a.length);
		for (i in 0...length) r[i] = a[i + pos];
		return r;
	}
	public static function fromBytes(bytes:Bytes, bytePos:Int = 0, ?length:Int):UInt8Array
		return fromData(ArrayBufferView.fromBytes(bytes, bytePos, (length == null ? (bytes.length - bytePos) : length)).getData());
}
