class Main {
	static function main() {
		var y = haxe.io.Bytes.alloc(6);
		function t(f:Void->Void) { try f() catch (e) trace(e.message); trace(y.toHex()); }
		t(() -> y.setInt32(3, 0x12345678));
		t(() -> y.setUInt16(5, 0x0102));
		t(() -> y.setInt64(1, haxe.Int64.make(0x0a0b0c0d, 0x01020304)));
		t(() -> y.setInt32(-1, 7));
		trace([1].lastIndexOf(1, -2), [1, 2, 1].lastIndexOf(1, -4));
	}
}
