package sys.io;

class FileOutput extends haxe.io.Output {
	var fd:Int;

	@:allow(Sys) @:allow(sys.io.File) function new(fd:Int) this.fd = fd;
	override public function writeByte(c:Int):Void {
		var b = haxe.io.Bytes.alloc(1);
		b.set(0, c);
		OpenFiles.write(fd, b.raw(), 0, 1);
	}
	override public function writeBytes(s:haxe.io.Bytes, pos:Int, len:Int):Int {
		if (pos < 0 || len < 0 || pos > s.length - len) throw haxe.io.Error.OutsideBounds;
		OpenFiles.write(fd, s.raw(), pos, len);
		return len;
	}
	override public function flush():Void OpenFiles.flush(fd);
	public function seek(p:Int, pos:FileSeek):Void OpenFiles.seek(fd, p, pos.getIndex());
	public function tell():Int return OpenFiles.tell(fd);
	override public function close():Void {
		OpenFiles.close(fd);
		fd = -1;
	}
}
