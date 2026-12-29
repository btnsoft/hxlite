function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.io.Bytes.ofHex("é1").toHex());
}
