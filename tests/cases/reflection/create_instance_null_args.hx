function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Type.createInstance(A,null)!=null);
}
class A { public static var s=2; public function new() {} }
