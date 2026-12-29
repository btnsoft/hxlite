function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->Type.createEnum(E,"Q",[1,"a",3]));
	p(()->Type.createEnum(E,"Q",[]));
	p(()->Type.createEnum(E,"P",[1]));
}
enum E { P; Q(a:Int,?b:String); }
