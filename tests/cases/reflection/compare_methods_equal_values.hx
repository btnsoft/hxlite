function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Reflect.compareMethods(1,1));
	var a:Dynamic=[1]; p(()->Reflect.compareMethods(a,a));
}
