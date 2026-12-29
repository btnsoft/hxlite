package sys.net;

class UdpSocket extends Socket {
	public function new() super();
	public function setBroadcast(b:Bool):Void @:privateAccess Socket.missing();
	public function sendTo(buf:haxe.io.Bytes, pos:Int, len:Int, addr:Address):Int return @:privateAccess Socket.missing();
	public function readFrom(buf:haxe.io.Bytes, pos:Int, len:Int, addr:Address):Int return @:privateAccess Socket.missing();
}
