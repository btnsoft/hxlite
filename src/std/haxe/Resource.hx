package haxe;

/* Data embedded in the program while it was compiled. */
class Resource {
	static function raw(name:String):Null<haxe.io.RawBytes>;

	public static function listNames():Array<String>;
	public static function getString(name:String):String {
		var b = getBytes(name);
		return b == null ? null : b.toString();
	}
	public static function getBytes(name:String):haxe.io.Bytes {
		if (name == null) throw "Null Access";
		var b = raw(name);
		return b == null ? null : haxe.io.Bytes.ofRaw(b);
	}
}
