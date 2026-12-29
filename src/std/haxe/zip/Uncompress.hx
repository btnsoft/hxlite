package haxe.zip;

import haxe.io.Bytes;

private class Source extends haxe.io.Input {
	public var bytes:Bytes;
	public var pos:Int;

	public function new() {}
	override function readByte():Int {
		if (pos >= bytes.length) throw new haxe.io.Eof();
		return bytes.get(pos++);
	}
}

class Uncompress {
	final source = new Source();
	final bare:Bool;
	var stream:InflateImpl;

	/* Negative window bits mean a stream without header and checksum. */
	public function new(?windowBits:Int):Void bare = windowBits != null && windowBits < 0;
	public function execute(src:Bytes, srcPos:Int, dst:Bytes, dstPos:Int):{done:Bool, read:Int, write:Int} {
		source.bytes = src;
		source.pos = srcPos;
		if (stream == null) stream = new InflateImpl(source, !bare, !bare);
		var n = stream.readBytes(dst, dstPos, dst.length - dstPos), done = stream.atEnd();
		return {done: done, read: source.pos - srcPos, write: n};
	}
	public function setFlushMode(f:FlushMode):Void {}
	public function close():Void stream = null;
	public static function run(src:Bytes, ?bufsize:Int):Bytes return InflateImpl.run(new haxe.io.BytesInput(src), bufsize == null ? 65536 : bufsize);
}
