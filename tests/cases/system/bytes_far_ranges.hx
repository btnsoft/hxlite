class Main {
	static function t(n:String, f:() -> Any) trace(n, try Std.string(f()) catch (e:Dynamic) "! " + e);
	static function main() {
		var b = haxe.io.Bytes.alloc(3), max = 2147483647;
		var out = new haxe.io.BytesBuffer();
		t("add", () -> { out.addBytes(b, max, max); 0; });
		t("length", () -> out.length);
		t("sub", () -> b.sub(max, max));
		t("blit", () -> { b.blit(1, b, max, max); 0; });
		t("fill", () -> { b.fill(max, max, 1); 0; });
		t("string", () -> b.getString(max, 2));
		t("int32", () -> b.getInt32(0));
		t("int16", () -> b.getUInt16(2));
		t("int32 far", () -> b.getInt32(max));
		t("array", () -> haxe.io.Int32Array.fromBytes(b, 4, max));
		t("last", () -> "aé".lastIndexOf("", -1));
	}
}
