function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->{ var a:Dynamic=[1,2,3]; a.length=1; a; });
}
