function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.crypto.Sha256.encode("é"));
	p(()->haxe.crypto.Sha224.encode("é"));
}
