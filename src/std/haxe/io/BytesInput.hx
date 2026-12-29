package haxe.io;

class BytesInput extends Input {
	public var position(get, set):Int;
	public var length(get, never):Int;
	var b:Bytes;
	var pos:Int;
	var len:Int;
	var totlen:Int;

	public function new(b:Bytes, ?pos:Int, ?len:Int) {
		if (pos == null) pos = 0;
		if (len == null) len = b.length - pos;
		// Eval adds two Ints here. Bytes.get and Bytes.blit still check the actual backing range.
		if (pos < 0 || len < 0 || pos + len > b.length) throw Error.OutsideBounds;
		this.b = b;
		this.pos = pos;
		this.len = totlen = len;
	}
	function get_position():Int return pos;
	function get_length():Int return totlen;
	function set_position(p:Int):Int {
		p = p < 0 ? 0 : p > totlen ? totlen : p;
		len = totlen - p;
		return pos = p;
	}
	override public function readByte():Int {
		if (len == 0) throw new Eof();
		len--;
		return b.get(pos++);
	}
	override public function readBytes(buf:Bytes, pos:Int, len:Int):Int {
		if (pos < 0 || len < 0 || pos > buf.length - len) throw Error.OutsideBounds;
		if (this.len == 0 && len > 0) throw new Eof();
		if (len > this.len) len = this.len;
		buf.blit(pos, b, this.pos, len);
		this.pos += len;
		this.len -= len;
		return len;
	}
}
