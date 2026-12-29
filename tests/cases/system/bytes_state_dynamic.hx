import haxe.io.Bytes;
import haxe.io.BytesBuffer;
class Main {
	static function main() {
		var b = new BytesBuffer();
		var src = Bytes.ofString("abc");
		var text:Dynamic = "bad", far:Dynamic = 4294967297.0, fraction:Dynamic = 1.75;
		function put(fn:Void->Void) try fn() catch (e:Dynamic) trace(e, b.length);
		b.addByte(1);
		put(() -> b.addInt32(text));
		put(() -> b.addInt64(text));
		put(() -> b.addInt64(haxe.Int64.make(text, 1)));
		put(() -> b.addFloat(text));
		put(() -> b.addDouble(text));
		put(() -> b.addBytes(src, text, 1));
		put(() -> b.addBytes(src, far, 1));
		put(() -> b.addBytes(src, 0, far));
		b.addBytes(src, fraction, 1);
		trace(b.length, b.getBytes().toHex());
	}
}
