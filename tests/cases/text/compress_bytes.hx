function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.zip.Compress.run(haxe.io.Bytes.ofString("abcabcabcabcdabc"),6).toHex());
}
