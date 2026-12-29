class Main { static function main() { var o = new haxe.io.BytesBuffer(); var n:Null<Int> = null; try o.addInt32(n) catch (e:Dynamic) trace(e); trace(o.length); trace(o.getBytes().toHex()); } }
