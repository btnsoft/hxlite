import haxe.ds.Vector;
class Main { static function main() { var v = Vector.fromArrayCopy([2, 1]); try { v.sort((a, b) -> a - b); trace(v); } catch (e) trace(e.message); } }
