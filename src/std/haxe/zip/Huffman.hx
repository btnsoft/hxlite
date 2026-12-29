package haxe.zip;

/* A decoding tree. A table takes n bits at once, the first of them being the lowest. */
enum Huffman {
	Found(i:Int);
	NeedBit(left:Huffman, right:Huffman);
	NeedBits(n:Int, table:Array<Huffman>);
}

class HuffTools {
	public function new() {}

	/* The code lengths in lengths[pos...pos + nlengths] describe the whole tree: read from left to right
	   its leaves are the symbols ordered by length, then by number. Lengths stay below maxbits. */
	public function make(lengths:Array<Int>, pos:Int, nlengths:Int, maxbits:Int):Huffman {
		if (nlengths == 1) return NeedBit(Found(0), Found(0));
		if (maxbits > 32) throw "Invalid huffman";
		var order:Array<Array<Int>> = [for (_ in 0...maxbits) []];
		for (i in 0...nlengths) {
			var n = lengths[pos + i];
			if (n >= maxbits) throw "Invalid huffman";
			order[n].push(i);
		}
		var next = [for (_ in order) 0];
		function node(depth:Int):Huffman {
			if (depth >= maxbits) throw "Invalid huffman";
			if (depth > 0 && next[depth] < order[depth].length) return Found(order[depth][next[depth]++]);
			var left = node(depth + 1);
			return NeedBit(left, node(depth + 1));
		}
		return pack(node(0));
	}
	/* bits every path has at least */
	static function shallow(t:Huffman):Int
		return switch t {
			case NeedBit(a, b):
				var x = shallow(a), y = shallow(b);
				(x < y ? x : y) + 1;
			case _: 0;
		}
	static function pack(t:Huffman):Huffman
		return switch t {
			case NeedBit(a, b):
				var n = shallow(t);
				n == 1 ? NeedBit(pack(a), pack(b)) : NeedBits(n, [for (i in 0...1 << n) pack(follow(t, i, n))]);
			case _: t;
		}
	static function follow(t:Huffman, bits:Int, n:Int):Huffman {
		for (i in 0...n) switch t {
			case NeedBit(a, b): t = (bits >> i) & 1 == 0 ? a : b;
			case _:
		}
		return t;
	}
}
