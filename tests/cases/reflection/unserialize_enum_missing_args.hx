function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->haxe.Unserializer.run("wy1:Ey1:Q:0"));
}
enum E { P; Q(a:Int,?b:String); }
