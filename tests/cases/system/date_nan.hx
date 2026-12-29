function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Date.fromTime(Math.NaN).toString());
	p(()->Date.fromTime(Math.NaN).getTime());
}
