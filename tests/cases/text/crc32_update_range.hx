function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var c=new haxe.crypto.Crc32();
	p(()->{ c.update(haxe.io.Bytes.ofHex("0102"),0,3); "ok"; });
}
