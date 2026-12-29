function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var F="sub/f.txt"; sys.io.File.saveContent(F,"abcdef");
	p(()->{ var o=sys.io.File.update(F); o.seek(5,SeekBegin); o.writeString("XYZ"); o.seek(-1,SeekEnd); o.writeString("Q"); var t=o.tell(); o.close(); t+" "+sys.io.File.getContent(F); });
}
