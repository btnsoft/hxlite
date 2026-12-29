import haxe.io.Bytes;
import haxe.io.BytesInput;
class Main {
	static function main() {
		var b = Bytes.ofString("abcd");
		var i = new BytesInput(b, 1, 2);
		trace(i.length, i.position, i.readByte(), i.position);
		var d = Bytes.alloc(2);
		trace(i.readBytes(d, 0, 2), i.position, d.toHex());
		trace(try Std.string(i.readByte()) catch (e:Dynamic) Std.string(e));
		for (p in [-1, 4, 2147483646])
			trace(try Std.string(new BytesInput(b, p, 1).length) catch (e:Dynamic) Std.string(e));
	}
}
