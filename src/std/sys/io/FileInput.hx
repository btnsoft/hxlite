package sys.io;

class FileInput extends haxe.io.Input {
	var fd:Int;
	var ended:Bool = false;

	@:allow(Sys) @:allow(sys.io.File) function new(fd:Int) this.fd = fd;
	override public function readByte():Int {
		var c = OpenFiles.getc(fd);
		if (c < 0) {
			ended = true;
			throw new haxe.io.Eof();
		}
		return c;
	}
	override public function readBytes(s:haxe.io.Bytes, pos:Int, len:Int):Int {
		if (pos < 0 || len < 0 || pos > s.length - len) throw haxe.io.Error.OutsideBounds;
		var n = OpenFiles.read(fd, s.raw(), pos, len);
		if (n == 0) {
			ended = true;
			throw new haxe.io.Eof();
		}
		return n;
	}
	public function seek(p:Int, pos:FileSeek):Void {
		ended = false;
		OpenFiles.seek(fd, p, pos.getIndex());
	}
	public function tell():Int return OpenFiles.tell(fd);
	public function eof():Bool return ended;
	override public function close():Void {
		OpenFiles.close(fd);
		fd = -1;
	}
}
