function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Date.fromTime(-1500.5).getTimezoneOffset());
	p(()->Date.fromTime(-62167219200000.).getTimezoneOffset());
}
