class Main { static function main() {
trace(try "" + haxe.Int64.make(-1, (null : Null<Int>)) catch (e) "! " + e.message);
var n:Null<Int> = null, x:haxe.Int64 = null;
trace(try haxe.Int64.toStr(haxe.Int64.make(1, n)) catch (e) "! " + e.message);
trace(try Std.string(haxe.Int64.make(n, 1)) catch (e) "! " + e.message);
trace(try [haxe.Int64.make(n, 1)].join(",") catch (e) "! " + e.message);
trace(haxe.Int64.ofInt(5)); trace([haxe.Int64.ofInt(5)]); trace("" + haxe.Int64.ofInt(5)); 
var o:Dynamic = haxe.Int64.ofInt(7); trace(o); trace(o.high, o.low); trace(Std.string(o)); trace(Type.getClassName(Type.getClass(o)));
trace(try x == haxe.Int64.ofInt(1) catch (e) false); trace(try (null : haxe.Int64) == haxe.Int64.ofInt(1) catch (e) e.message != "");
} }
