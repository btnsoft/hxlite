package haxe.crypto;

class Crc32 {
	var crc = 0xFFFFFFFF;

	public function new() {}
	public function byte(b:Int) {
		var x = (crc ^ b) & 0xFF;
		for (_ in 0...8) x = x & 1 == 1 ? (x >>> 1) ^ 0xEDB88320 : x >>> 1;
		crc = (crc >>> 8) ^ x;
	}
	public function update(b:haxe.io.Bytes, pos, len) for (i in pos...pos + len) {
		var v = b.get(i);
		byte(v == null ? 0 : v);
	}
	public function get() return ~crc;
	public static function make(data:haxe.io.Bytes):Int {
		var c = new Crc32();
		c.update(data, 0, data.length);
		return c.get();
	}
}
