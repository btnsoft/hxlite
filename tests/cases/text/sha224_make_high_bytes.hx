function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.crypto.Sha224.make(haxe.io.Bytes.ofHex("80")).toHex());
	p(()->haxe.crypto.Sha224.make(haxe.io.Bytes.ofHex("00017f80fffe")).toHex());
}
