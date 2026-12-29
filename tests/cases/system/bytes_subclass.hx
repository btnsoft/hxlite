import haxe.io.*;
class My extends Bytes {
	public var tag:String;
	public function new(n:Int, tag) { var b = Bytes.alloc(n); b.fill(0, n, 7); super(n, b.getData()); this.tag = tag; }
	override public function get(p:Int):Int return super.get(p) + 1;
}
@:access(haxe.io.Bytes) class Main {
	static function main() {
		var b = Bytes.ofString("abc"), d = b.getData();
		var m = new My(3, "t");
		Sys.println(m.length + " " + m.tag + " " + m.get(0) + " " + m.toHex() + " " + m.sub(1, 2).toHex() + " " + Std.isOfType(m, Bytes));
		m.set(0, 9); Sys.println(m.get(0) + " " + m.compare(b) + " " + Type.getClassName(Type.getClass(m)));
		b.blit(0, m, 1, 2); Sys.println(b.toHex() + " " + Bytes.ofData(d).toHex());
		var c = Bytes.ofData(d); c.set(0, 65); Sys.println(b.get(0) + " " + (c == b) + " " + (b.getData() == d) + " " + (Bytes.ofData(d) == b));
		Sys.println(Bytes.fastGet(d, 1)); var e:BytesData = d; Sys.println(e == d);
		var n:Bytes = new Bytes(2, d); Sys.println(n.length + " " + n.toHex() + " " + n.get(2));
		var w = new BytesOutput(); w.writeBytes(m, 0, 3); Sys.println(w.getBytes().toHex()); Sys.println(haxe.crypto.Md5.make(m).toHex());
		Sys.println(Std.string(b) + " " + Type.typeof(b) + " " + Std.isOfType(d, Bytes));
		Sys.println(haxe.Serializer.run(b)); Sys.println((haxe.Unserializer.run(haxe.Serializer.run(b)):Bytes).toHex());
	}
}
