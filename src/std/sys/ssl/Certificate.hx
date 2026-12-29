package sys.ssl;

/* Typed like the real one; reading certificates is not part of ISO C. */
class Certificate {
	public var commonName(get, null):Null<String>;
	public var altNames(get, null):Array<String>;
	public var notBefore(get, null):Date;
	public var notAfter(get, null):Date;

	public static function loadFile(file:String):Certificate return missing();
	public static function loadPath(path:String):Certificate return missing();
	public static function fromString(str:String):Certificate return missing();
	public static function loadDefaults():Certificate return missing();
	public function subject(field:String):Null<String> return missing();
	public function issuer(field:String):Null<String> return missing();
	public function next():Null<Certificate> return missing();
	public function add(pem:String):Void missing();
	public function addDER(der:haxe.io.Bytes):Void missing();
	private function get_commonName():Null<String> return missing();
	private function get_altNames():Array<String> return missing();
	private function get_notBefore():Date return missing();
	private function get_notAfter():Date return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.ssl.Certificate needs more than the standard C library";
}
