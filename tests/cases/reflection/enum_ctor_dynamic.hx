function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var x:Dynamic=E;
	p(()->x.Q(1));
}
enum E { P; Q(a:Int,?b:String); }
