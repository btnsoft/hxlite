function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	var al:Dynamic=haxe.io.Bytes.alloc;
	p(()->al("a").length);
	p(()->al(1.5).length);
	p(()->{ var b:haxe.io.Bytes=al("a"); b.get(0); });
	p(()->{ var b:haxe.io.Bytes=al("a"); b.set(0,5); b.get(0); });
	p(()->{ var b:haxe.io.Bytes=al([1]); b.setInt32(0,-1); b.fill(0,9,1); b.toHex(); });
	p(()->{ var b:haxe.io.Bytes=al(true); b.sub(0,4).toHex(); });
}
