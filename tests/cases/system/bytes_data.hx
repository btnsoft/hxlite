import haxe.io.*;
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + e.message);
static function main() {
 var b = Bytes.ofString("abc"); var d = b.getData();
 t("len", () -> d.length); t("get", () -> d[1]); t("set", () -> { d[1] = 120; b.toString(); });
 t("out", () -> d[9]); t("str", () -> d); t("eq", () -> Bytes.ofData(d) == b);
 t("sub", () -> d.sub(1, 1)); t("fg", () -> Bytes.fastGet(d, 0));
 t("seteq", () -> { d[0] += 1; b.toString(); });
 t("fields", () -> Reflect.fields(b)); t("cls", () -> Type.getClassName(Type.getClass(d)));
 t("raw", () -> Bytes.ofString("é", RawNative).length);
 t("i64", () -> { var x = Bytes.alloc(8); x.setInt64(0, haxe.Int64.make(-1, 5)); Std.string(x.getInt64(0)) + x.toHex(); });
 t("hex", () -> Bytes.ofHex("0aFf").toHex()); t("hexodd", () -> Bytes.ofHex("0aF").toHex()); t("hexbad", () -> Bytes.ofHex("zz").toHex());
 t("cmp", () -> [Bytes.ofString("a").compare(Bytes.ofString("b")), Bytes.ofString("ab").compare(Bytes.ofString("a")), Bytes.ofString("a").compare(Bytes.ofString("a"))]);
 t("getstr", () -> b.getString(1, 9)); t("blit", () -> { b.blit(0, b, 2, 9); 0; });
 t("fill", () -> { b.fill(0, 2, 300); b.toHex(); }); t("fillout", () -> { b.fill(2, 2, 3); 0; });
 t("dbl", () -> { var x = Bytes.alloc(12); x.setDouble(1, 1.5); x.setFloat(9 - 1, 0.1); x.getDouble(1) + " " + x.getFloat(8); });
 t("dblout", () -> { Bytes.alloc(3).setDouble(0, 1); 0; }); t("i32out", () -> Bytes.alloc(3).getInt32(0)); t("u16", () -> Bytes.alloc(3).getUInt16(2));
 t("u16v", () -> { var x = Bytes.alloc(2); x.setUInt16(0, 0x1FFFF); x.getUInt16(0); });
 t("setbig", () -> { var x = Bytes.alloc(1); x.set(0, 511); x.get(0); });
 t("subneg", () -> b.sub(-1, 1)); t("subbig", () -> b.sub(1, 5));
}}
