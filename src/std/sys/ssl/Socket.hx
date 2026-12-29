package sys.ssl;

/* Like sys.net.Socket it can be named and extended, but creating one is refused. */
class Socket extends sys.net.Socket {
	public static var DEFAULT_VERIFY_CERT:Null<Bool> = true;
	public static var DEFAULT_CA:Null<Certificate>;

	public var verifyCert:Null<Bool>;

	public function new():Void super();
	public function handshake():Void missing();
	public function setCA(cert:Certificate):Void missing();
	public function setHostname(name:String):Void missing();
	public function setCertificate(cert:Certificate, key:Key):Void missing();
	public function addSNICertificate(cbServernameMatch:String->Bool, cert:Certificate, key:Key):Void missing();
	public function peerCertificate():Certificate return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.ssl.Socket needs more than the standard C library";
}
