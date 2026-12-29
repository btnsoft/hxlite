package sys.ssl;

class Key {
	public static function loadFile(file:String, ?isPublic:Bool, ?pass:String):Key return missing();
	public static function readPEM(data:String, isPublic:Bool, ?pass:String):Key return missing();
	public static function readDER(data:haxe.io.Bytes, isPublic:Bool):Key return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.ssl.Key needs more than the standard C library";
}
