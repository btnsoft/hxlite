function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.zip.InflateImpl.run(new haxe.io.BytesInput(haxe.io.Bytes.ofHex("789c4b040000620063"))).toHex());
}
