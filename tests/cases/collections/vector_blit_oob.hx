class Main { static function main() { var v = new haxe.ds.Vector<Int>(2); try { haxe.ds.Vector.blit(v, 1, v, 0, 2); trace(v); } catch (e) trace(e.message); } }
