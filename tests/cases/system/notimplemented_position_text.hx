function p(f:Void->Dynamic) Sys.println(try Std.string(f()) catch(e:haxe.Exception) "EXC "+e.message);
function main() {
	p(()->DateTools.format(Date.fromTime(0),"%Q"));
	p(()->{ try { DateTools.format(Date.fromTime(0),"%Q"); null; } catch(e:haxe.Exception) e.toString(); });
}
