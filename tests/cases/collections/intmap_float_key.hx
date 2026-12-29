function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var m=[1=>1,2=>2]; var g:Dynamic=m.get, r:Dynamic=m.remove;
	p(()->g(1.5)); p(()->r(1.5)); p(()->m.toString());
}
