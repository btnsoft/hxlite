function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var f:Dynamic=new haxe.io.BytesBuffer().addByte; p(()->f("a"));
	var g:Dynamic=Std.random; p(()->g("a"));
	var h:Dynamic="abcab".substr; p(()->h(0,1.5));
	var b:Dynamic=haxe.io.Bytes.ofString("abc").get; p(()->b("a"));
}
