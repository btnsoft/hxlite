function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var F="sub/f.txt"; sys.io.File.saveContent(F,"abcdef");
	p(()->{ var f=sys.io.File.read(F); f.close(); f.eof(); });
}
