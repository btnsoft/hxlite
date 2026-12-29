function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->{ var b=new StringBuf(); b.addSub("\n\t x \r",1,-3); "["+b.toString()+"]"; });
	p(()->{ var b=new StringBuf(); b.addSub("abcdef",1,-3); "["+b.toString()+"]"; });
}
