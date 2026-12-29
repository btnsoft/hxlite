package haxe.io;

/* Raw memory block owned by the virtual machine. */
@:noCompletion extern class RawBytes {
	/* Validate dynamic arguments before reserving space or writing a partial value. */
	static function asInt(v:Int):Int;
	static function asIndex(v:Int):Int;
	static function asNumber(v:Float):Float;
	static function checkInstance(v:haxe.Int64):Void;
	static function checkBytes(v:Bytes):Void;
	static function alloc(n:Int):RawBytes;
	static function part(from:BytesData, n:Int):RawBytes;
	static function size(b:RawBytes):Int;
	static function get(b:RawBytes, i:Int):Null<Int>;
	/* n bytes, the lowest first; null or false when the place or the value is missing or outside */
	static function read(b:RawBytes, at:Int, n:Int):Null<Int>;
	static function write(b:RawBytes, at:Int, n:Int, v:Int):Bool;
	static function set(b:RawBytes, i:Int, v:Int):Bool;
	static function blit(to:RawBytes, at:Int, from:RawBytes, pos:Int, len:Int):Bool;
	static function fill(b:RawBytes, at:Int, len:Int, v:Int):Bool;
	static function compare(a:RawBytes, b:RawBytes):Int;
	static function string(b:RawBytes, at:Int, len:Int):Null<String>;
	static function valid(b:RawBytes):Bool;
	static function ofString(s:String):RawBytes;
}
