package haxe.io;

class BytesOutput extends Output {
	public var length(get, never):Int;
	var b:BytesBuffer;

	public function new() b = new BytesBuffer();
	function get_length():Int return b.length;
	override function writeByte(c:Int) b.addByte(c);
	override function writeBytes(buf:Bytes, pos:Int, len:Int):Int {
		b.addBytes(buf, pos, len);
		return len;
	}
	public function getBytes():Bytes return b.getBytes();
}
