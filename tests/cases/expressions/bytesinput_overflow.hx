function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->{ var i=new haxe.io.BytesInput(haxe.io.Bytes.alloc(4),2147483647,1); i.length; });
}
