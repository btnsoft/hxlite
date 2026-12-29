enum abstract Width<@:const N>(Int) to Int {
	var Byte:Width<8> = 8;
	var Word:Width<16> = 16;
	public static inline var Bits = 32;
}

enum abstract Flag<T>(Int) to Int {
	var Ready = 1;
}

class Main {
	static function main() {
		var n:Width<16> = Word;
		trace([Width.Byte, n, Width.Bits, Flag.Ready]);
	}
}
