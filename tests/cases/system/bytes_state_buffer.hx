import haxe.io.Bytes;
import haxe.io.BytesBuffer;
import haxe.Int64;
class Main {
	static function main() {
		var b = new BytesBuffer();
		var n:Null<Int> = null, f:Null<Float> = null, i:Null<Int64> = null;
		b.addString("123456789012345");
		var before = b.getBytes();
		function put(fn:Void->Void) {
			try fn() catch (e:Dynamic) trace(e, b.length, b.getBytes().compare(before));
		}
		put(() -> b.addInt32(n));
		put(() -> b.addInt64(Int64.make(n, 7)));
		put(() -> b.addInt64(Int64.make(9, n)));
		put(() -> b.addInt64(i));
		put(() -> b.addDouble(f));
		put(() -> b.addFloat(f));
		put(() -> b.addByte(n));
		put(() -> b.addBytes(before, n, 1));
		put(() -> b.addBytes(before, 1, n));
		put(() -> b.addBytes(null, -1, 0));
		put(() -> b.addBytes(before, 15, 1));
		put(() -> b.add(null));
		put(() -> b.addString(null));
		b.addByte(0xff);
		b.addInt32(0x10203040);
		b.addInt64(Int64.make(1, -1));
		b.addFloat(1.5);
		b.addDouble(0.5);
		b.addBytes(Bytes.ofString("abc"), 1, 2);
		trace(before.toString(), b.length, b.getBytes().sub(before.length, b.length - before.length).toHex());
	}
}
