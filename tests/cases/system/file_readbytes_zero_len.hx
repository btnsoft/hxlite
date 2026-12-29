function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var F="sub/f.txt"; sys.io.File.saveContent(F,"abcdef");
	p(()->sys.io.File.read(F).readBytes(haxe.io.Bytes.alloc(4),0,0));
}
