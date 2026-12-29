package haxe;

@:deprecated('haxe.Utf8 is deprecated. Use UnicodeString instead.')
class Utf8 {
	var text:String;

	public function new(?size:Int) text = "";
	public inline function addChar(c:Int):Void text += String.fromCharCode(c);
	public inline function toString():String return text;

	public static function iter(s:String, chars:Int->Void) for (i in 0...s.length) chars(s.charCodeAt(i));
	public static function encode(s:String):String {
		var b = haxe.io.Bytes.ofString(s);
		return [for (i in 0...b.length) String.fromCharCode(b.get(i))].join("");
	}
	public static function decode(s:String):String {
		var b = new haxe.io.BytesBuffer();
		for (i in 0...s.length) b.addByte(s.charCodeAt(i));
		return b.getBytes().toString();
	}
	public static inline function charCodeAt(s:String, index:Int):Int return s.charCodeAt(index);
	public static inline function validate(s:String):Bool return true;
	public static inline function length(s:String):Int return s.length;
	public static function compare(a:String, b:String):Int return a == b ? 0 : a > b ? 1 : -1;
	public static inline function sub(s:String, pos:Int, len:Int):String return s.substr(pos, len);
}
