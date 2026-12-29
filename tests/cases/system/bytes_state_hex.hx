import haxe.io.Bytes;
class Main {
	static function main() {
		for (s in ["", "00fA", "zz", "é1", "é", "éa1", "你f", "βß", "😀", "a😀b", "😃A"])
			trace(try Bytes.ofHex(s).toHex() catch (e:Dynamic) Std.string(e));
	}
}
