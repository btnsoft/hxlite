function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var f:Dynamic=Date.fromTime(0).getTime; p(()->f(1));
}
