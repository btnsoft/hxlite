package eval;

import haxe.io.Bytes;
import haxe.io.RawBytes;

/* An immutable byte string. Only conversion to String interprets the bytes as UTF-8. */
abstract NativeString(NativeStringData) {
	public var length(get, never):Int;
	inline function get_length():Int return NativeStringData.size(this);

	@:from public static function fromString(s:String):NativeString return s == null ? null : cast NativeStringData.copy(s);
	@:from public static function fromBytes(b:Bytes):NativeString return cast NativeStringData.copy(b.raw());

	public function char(index:Int):String {
		if (index < 0 || index >= length) throw "index out of bounds";
		return Std.string(NativeStringData.slice(this, index, 1));
	}

	public function code(index:Int):Int return NativeStringData.code(this, index);

	public function sub(start:Int, ?length:Int):NativeString {
		return cast NativeStringData.slice(this, start, length);
	}

	public function toString():String return Std.string(this);
	public function toBytes():Bytes return Bytes.ofRaw(NativeStringData.bytes(this));

	@:op(A + B)
	public function concat(s:NativeString):NativeString return cast NativeStringData.concat(this, cast s);
}

private class NativeStringData {
	public static function copy(data:Dynamic):NativeStringData;
	public static function size(s:NativeStringData):Int;
	public static function code(s:NativeStringData, index:Int):Int;
	public static function slice(s:NativeStringData, start:Int, length:Null<Int>):NativeStringData;
	public static function bytes(s:NativeStringData):RawBytes;
	public static function concat(s:NativeStringData, other:NativeStringData):NativeStringData;
}
