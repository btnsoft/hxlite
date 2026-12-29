function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var F="sub/f.txt"; sys.io.File.saveContent(F,"abcdef");
	p(()->{ var o=sys.io.File.update(F); o.seek(9,SeekBegin); o.writeString("Z"); o.seek(-1,SeekEnd); o.writeString("Y"); var t=o.tell(); o.close(); t+" "+sys.io.File.getBytes(F).toHex(); });
}
