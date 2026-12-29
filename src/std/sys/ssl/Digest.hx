package sys.ssl;

import haxe.io.Bytes;

class Digest {
	public static function make(data:Bytes, alg:DigestAlgorithm):Bytes
		return switch alg {
			case MD5: haxe.crypto.Md5.make(data);
			case SHA1: haxe.crypto.Sha1.make(data);
			case SHA224: haxe.crypto.Sha224.make(data);
			case SHA256: haxe.crypto.Sha256.make(data);
			case _: throw 'UNSUPPORTED: sys.ssl.Digest.make with $alg';
		}
	public static function sign(data:Bytes, privKey:Key, alg:DigestAlgorithm):Bytes return missing();
	public static function verify(data:Bytes, signature:Bytes, pubKey:Key, alg:DigestAlgorithm):Bool return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: signatures of sys.ssl.Digest need more than the standard C library";
}
