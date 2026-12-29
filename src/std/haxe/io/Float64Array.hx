package haxe.io;

typedef Float64ArrayData = ArrayBufferView.ArrayBufferViewData;

abstract Float64Array(Float64ArrayData) {
	public static inline var BYTES_PER_ELEMENT = 8;

	public var length(get, never):Int;
	public var view(get, never):ArrayBufferView;

	public inline function new(elements:Int) this = new ArrayBufferView(elements * BYTES_PER_ELEMENT).getData();

	inline function get_length() return this.byteLength >> 3;
	public inline function get_view():ArrayBufferView return ArrayBufferView.fromData(this);
	@:arrayAccess public inline function get(index:Int):Float return this.bytes.getDouble((index << 3) + this.byteOffset);
	@:arrayAccess public inline function set(index:Int, value:Float):Float {
		if (index >= 0 && index < length) this.bytes.setDouble((index << 3) + this.byteOffset, value);
		return value;
	}
	public inline function sub(begin:Int, ?length:Int):Float64Array return fromData(this.sub(begin << 3, length == null ? null : length << 3));
	public inline function subarray(?begin:Int, ?end:Int):Float64Array return fromData(this.subarray(begin == null ? null : begin << 3, end == null ? null : end << 3));
	public inline function getData():Float64ArrayData return this;
	public static function fromData(d:Float64ArrayData):Float64Array return cast d;
	public static function fromArray(a:Array<Float>, pos:Int = 0, ?length:Int):Float64Array {
		if (length == null) length = a.length - pos;
		if (pos < 0 || length < 0 || pos > a.length - length) throw Error.OutsideBounds;
		var r = new Float64Array(a.length);
		for (i in 0...length) r[i] = a[i + pos];
		return r;
	}
	public static function fromBytes(bytes:Bytes, bytePos:Int = 0, ?length:Int):Float64Array
		return fromData(ArrayBufferView.fromBytes(bytes, bytePos, (length == null ? (bytes.length - bytePos) >> 3 : length) << 3).getData());
}
