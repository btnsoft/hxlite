function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Std.string(Type.resolveClass("E")));
}
enum E { P; Q(a:Int,?b:String); }
