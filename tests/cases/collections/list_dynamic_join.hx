function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var l:Dynamic=Lambda.list([1,2]); p(()->l.join());
}
