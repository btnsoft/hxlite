import haxe.io.Bytes;

// The result is declared with a field "wriet", but the object has "write".
class Main {
	static function main() {
		var c = new haxe.zip.Compress(9);
		c.setFlushMode(FINISH);
		var r:Dynamic = c.execute(Bytes.ofString("hello"), 0, Bytes.alloc(100), 0);
		trace(Reflect.fields(r), r.write > 0, r.read, r.done);
	}
}
