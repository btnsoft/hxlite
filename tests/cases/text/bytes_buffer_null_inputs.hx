class Main { static function t(f:Void->Void) try { f(); trace("ok"); } catch (e:Dynamic) trace(e);
static function main() { var o = new haxe.io.BytesBuffer(); var n:Null<Float> = null; t(() -> o.addDouble(n)); t(() -> o.addFloat(n)); t(() -> o.addString(null)); t(() -> o.add(null)); t(() -> o.addBytes(null, 0, 1)); trace(o.length); } }
