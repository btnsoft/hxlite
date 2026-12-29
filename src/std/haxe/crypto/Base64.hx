package haxe.crypto;

import haxe.io.Bytes;

class Base64 {
	public static var CHARS(default, null) = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	public static var BYTES(default, null) = Bytes.ofString(CHARS);
	public static var URL_CHARS(default, null) = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	public static var URL_BYTES(default, null) = Bytes.ofString(URL_CHARS);

	static function enc(b:Bytes, alphabet:Bytes, pad:Bool) {
		var s = new BaseCode(alphabet).encodeBytes(b).toString();
		if (pad) while (s.length % 4 != 0) s += "=";
		return s;
	}
	static function dec(s:String, alphabet:Bytes, pad:Bool) {
		if (s == null) throw "Null Access";
		if (pad) while (s.length > 0 && StringTools.fastCodeAt(s, s.length - 1) == "=".code) s = s.substr(0, s.length - 1);
		return new BaseCode(alphabet).decodeBytes(Bytes.ofString(s));
	}

	public static function encode(bytes:Bytes, complement = true):String return enc(bytes, BYTES, complement);
	public static function decode(str:String, complement = true):Bytes return dec(str, BYTES, complement);
	public static function urlEncode(bytes:Bytes, complement = false):String return enc(bytes, URL_BYTES, complement);
	public static function urlDecode(str:String, complement = false):Bytes return dec(str, URL_BYTES, complement);
}
