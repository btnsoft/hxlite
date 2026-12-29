@:forward
@:access(StringTools)
abstract UnicodeString(String) from String to String {
	public var length(get, never):Int;

	static public function validate(bytes:haxe.io.Bytes, encoding:haxe.io.Encoding):Bool {
		if (encoding != UTF8) throw "UnicodeString.validate: RawNative encoding is not supported";
		var i = 0, n = bytes.length;
		while (i < n) {
			var c = bytes.get(i++);
			if (c < 0x80) continue;
			var more = c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
			if (more == 0 || i + more > n) return false;
			var d = bytes.get(i);
			if (c == 0xE0 && d < 0xA0 || c == 0xED && d > 0x9F || c == 0xF0 && d < 0x90 || c == 0xF4 && d > 0x8F) return false;
			for (_ in 0...more) if (bytes.get(i++) & 0xC0 != 0x80) return false;
		}
		return true;
	}
	public inline function new(string:String):Void this = string;
	public inline function iterator():haxe.iterators.StringIteratorUnicode return new haxe.iterators.StringIteratorUnicode(this);
	public inline function keyValueIterator():haxe.iterators.StringKeyValueIteratorUnicode return new haxe.iterators.StringKeyValueIteratorUnicode(this);
	inline function get_length():Int return this.length;
	@:op(A < B) static function lt(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A <= B) static function lte(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A > B) static function gt(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A >= B) static function gte(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A == B) static function eq(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A != B) static function neq(a:UnicodeString, b:UnicodeString):Bool;
	@:op(A + B) static function add(a:UnicodeString, b:UnicodeString):UnicodeString;
	@:op(A += B) static function assignAdd(a:UnicodeString, b:UnicodeString):UnicodeString;
	@:op(A + B) @:commutative static function add1(a:UnicodeString, b:String):UnicodeString;
}
