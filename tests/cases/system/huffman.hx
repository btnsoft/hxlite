import haxe.zip.Huffman;
class Main { static function main() { var h = new HuffTools();
 for (l in [[2, 1, 3, 3], [1, 1], [5], [2, 2, 2, 2], [3, 3, 3, 3, 3, 2, 4, 4], [0, 1, 0, 2, 2], [1, 2], [9, 1], [0, 0]]) trace(l, try Std.string(h.make(l, 0, l.length, 6)) catch (e) "EXC " + e.message);
 trace(h.make([9, 9, 1, 2, 2], 2, 3, 10)); trace(try h.make([1, 1], 0, 2, 40) == null catch (e) e.message);
 trace(Std.string(h.make([for (i in 0...288) i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8], 0, 288, 10)).length);
} }
