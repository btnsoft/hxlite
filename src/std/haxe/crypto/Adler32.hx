package haxe.crypto;

class Adler32 {
	var a = 1;
	var b = 0;

	public function new() {}
	public function get() return (b << 16) | a;
	public function update(data:haxe.io.Bytes, pos:Int, len:Int) {
		for (i in pos...pos + len) {
			a = (a + data.get(i)) % 65521;
			b = (b + a) % 65521;
		}
	}
	public function equals(o:Adler32) return o.a == a && o.b == b;
	public function toString() return StringTools.hex(b, 8) + StringTools.hex(a, 8);

	public static function read(i:haxe.io.Input) {
		var r = new Adler32(), v = [for (_ in 0...4) i.readByte()];
		r.b = (v[0] << 8) | v[1];
		r.a = (v[2] << 8) | v[3];
		return r;
	}
	public static function make(b:haxe.io.Bytes) {
		var r = new Adler32();
		r.update(b, 0, b.length);
		return r.get();
	}
}
