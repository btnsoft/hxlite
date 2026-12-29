package haxe.io;

typedef ArrayBufferViewData = ArrayBufferViewImpl;

class ArrayBufferViewImpl {
	public var bytes:Bytes;
	public var byteOffset:Int;
	public var byteLength:Int;

	public function new(bytes, pos, length) {
		this.bytes = bytes;
		byteOffset = pos;
		byteLength = length;
	}
	public function sub(begin:Int, ?length:Int) {
		if (length == null) length = byteLength - begin;
		if (begin < 0 || length < 0 || begin + length > byteLength) throw Error.OutsideBounds;
		return new ArrayBufferViewImpl(bytes, byteOffset + begin, length);
	}
	public function subarray(?begin:Int, ?end:Int) {
		if (begin == null) begin = 0;
		if (end == null) end = byteLength - begin;
		return sub(begin, end - begin);
	}
}

abstract ArrayBufferView(ArrayBufferViewData) {
	public static var EMULATED(get, never):Bool;
	static inline function get_EMULATED() return false;

	public var buffer(get, never):Bytes;
	public var byteOffset(get, never):Int;
	public var byteLength(get, never):Int;

	public inline function new(size:Int) this = new ArrayBufferViewImpl(Bytes.alloc(size), 0, size);

	inline function get_byteOffset() return this.byteOffset;
	inline function get_byteLength() return this.byteLength;
	inline function get_buffer() return this.bytes;
	public inline function sub(begin:Int, ?length:Int):ArrayBufferView return fromData(this.sub(begin, length));
	public inline function subarray(?begin:Int, ?end:Int):ArrayBufferView return fromData(this.subarray(begin, end));
	public inline function getData():ArrayBufferViewData return this;
	public static inline function fromData(a:ArrayBufferViewData):ArrayBufferView return cast a;
	public static function fromBytes(bytes:Bytes, pos = 0, ?length:Int):ArrayBufferView {
		if (length == null) length = bytes.length - pos;
		if (pos < 0 || length < 0 || pos > bytes.length - length) throw Error.OutsideBounds;
		return fromData(new ArrayBufferViewImpl(bytes, pos, length));
	}
}
