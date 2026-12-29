package haxe.crypto;

import haxe.io.Bytes;

class Sha224 {
	static final H = [0xC1059ED8, 0x367CD507, 0x3070DD17, 0xF70E5939, 0xFFC00B31, 0x68581511, 0x64F98FA7, 0xBEFA4FA4];

	public static function encode(s:String):String return make(Bytes.ofString(s)).toHex();
	public static function make(b:Bytes):Bytes
		return Digest.run(b, H.copy(), true, Sha256.block, 7);
}
