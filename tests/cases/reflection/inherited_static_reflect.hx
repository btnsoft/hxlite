function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Reflect.field(B,"s"));
	p(()->Reflect.getProperty(B,"s"));
	p(()->Reflect.hasField(B,"s"));
}
class A { public static var s=2; public function new() {} }
class B extends A {}
