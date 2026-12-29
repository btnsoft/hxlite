package haxe.io;

class BufferInput extends Input {
	public var i:Input;
	public var buf:Bytes;
	public var available:Int;
	public var pos:Int;

	public function new(i, buf, pos = 0, available = 0) {
		this.i = i;
		this.buf = buf;
		this.pos = pos;
		this.available = available;
	}
	public function refill() {
		if (pos > 0) {
			buf.blit(0, buf, pos, available);
			pos = 0;
		}
		available += i.readBytes(buf, available, buf.length - available);
	}
	override function readByte() {
		if (available == 0) refill();
		var c = buf.get(pos);
		pos++;
		available--;
		return c;
	}
	override function readBytes(buf:Bytes, pos:Int, len:Int):Int {
		if (available == 0) refill();
		var size = len > available ? available : len;
		buf.blit(pos, this.buf, this.pos, size);
		this.pos += size;
		available -= size;
		return size;
	}
}
