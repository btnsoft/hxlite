package haxe.crypto;

import haxe.io.Bytes;

enum HashMethod {
	MD5;
	SHA1;
	SHA256;
}

class Hmac {
	final hash:Bytes->Bytes;

	public function new(hashMethod:HashMethod)
		hash = switch hashMethod {
			case MD5: Md5.make;
			case SHA1: Sha1.make;
			case SHA256: Sha256.make;
		}

	public function make(key:Bytes, msg:Bytes):Bytes {
		if (key.length > 64) key = hash(key);
		function round(mask:Int, tail:Bytes) {
			var b = Bytes.alloc(64 + tail.length);
			for (i in 0...64) b.set(i, (i < key.length ? key.get(i) : 0) ^ mask);
			b.blit(64, tail, 0, tail.length);
			return hash(b);
		}
		return round(0x5C, round(0x36, msg));
	}
}
