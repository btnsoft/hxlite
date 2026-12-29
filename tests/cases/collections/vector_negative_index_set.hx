function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->{ var v=new haxe.ds.Vector<Int>(2); v[-1]=5; 1; });
}
