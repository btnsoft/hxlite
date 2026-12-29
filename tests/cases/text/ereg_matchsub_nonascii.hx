function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->{ var r=~/\w+/g; r.matchSub("ééa,é",2) ? r.matchedPos() : null; });
	p(()->{ var r=~/\w+/g; r.matchSub("aéa",0,3) ? r.matchedPos() : null; });
	p(()->{ var r=~/a/; r.matchSub("aéa",4) ? 1 : 0; });
}
