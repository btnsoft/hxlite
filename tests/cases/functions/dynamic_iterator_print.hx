function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var a:Dynamic=[1]; p(()->a.iterator());
	var m:Dynamic=[1=>1]; p(()->m.keys());
}
