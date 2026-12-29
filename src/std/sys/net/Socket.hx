package sys.net;

/* Typed like the real one; ISO C has no sockets. */
class Socket {
	public var input(default, null):haxe.io.Input;
	public var output(default, null):haxe.io.Output;
	public var custom:Dynamic;

	public function new():Void missing();
	public function close():Void missing();
	public function read():String return missing();
	public function write(content:String):Void missing();
	public function connect(host:Host, port:Int):Void missing();
	public function listen(connections:Int):Void missing();
	public function shutdown(read:Bool, write:Bool):Void missing();
	public function bind(host:Host, port:Int):Void missing();
	public function accept():Socket return missing();
	public function peer():{host:Host, port:Int} return missing();
	public function host():{host:Host, port:Int} return missing();
	public function setTimeout(timeout:Float):Void missing();
	public function waitForRead():Void missing();
	public function setBlocking(b:Bool):Void missing();
	public function setFastSend(b:Bool):Void missing();
	public static function select(read:Array<Socket>, write:Array<Socket>, others:Array<Socket>,
		?timeout:Float):{read:Array<Socket>, write:Array<Socket>, others:Array<Socket>} return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.net.Socket needs more than the standard C library";
}
